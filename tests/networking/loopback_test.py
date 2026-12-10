"""Phase 8 integration over real loopback mTLS using only temporary keys and synthetic files."""
from contextlib import closing
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import socket
import sqlite3
import ssl
import subprocess
import sys
import tempfile
import threading
import time




def run(*args, code=0, token=None):
    result = subprocess.run([APP, *map(str, args)], check=False, capture_output=True, text=True, timeout=50)
    assert result.returncode == code, (args[0], result.returncode, result.stdout, result.stderr)
    if token:
        assert token in result.stdout, (token, result.stdout, result.stderr)
    return result.stdout


def openssl(*args, cwd):
    result = subprocess.run([OPENSSL, *args], cwd=cwd, capture_output=True, timeout=15, check=False)
    assert result.returncode == 0, result.stderr.decode(errors="replace")
    return result.stdout


def config(path, value):
    path.write_text(json.dumps(value), encoding="utf-8")
    if os.name != "nt":
        path.chmod(0o600)


def credentials(root):
    ca_config = root / "ca-extensions.cnf"
    ca_config.write_text("[req]\ndistinguished_name=subject\n[subject]\n[issuer]\n"
                         "basicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign,cRLSign\n"
                         "subjectKeyIdentifier=hash\n", encoding="ascii")
    openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj",
            "/CN=synthetic-ca", "-config", ca_config.name, "-extensions", "issuer",
            "-keyout", "ca.key", "-out", "ca.pem", cwd=root)
    pins = {}
    for i, name in enumerate(("coordinator", "agent-a", "agent-b", "unauthorized"), 1):
        ext = root / "extensions.cnf"
        usage = "serverAuth" if name.startswith("agent-") else "clientAuth"
        ext.write_text(f"basicConstraints=critical,CA:FALSE\nkeyUsage=digitalSignature,keyEncipherment\n"
                       f"extendedKeyUsage={usage}\nsubjectAltName=IP:127.0.0.1\n"
                       "subjectKeyIdentifier=hash\nauthorityKeyIdentifier=keyid:always,issuer\n",
                       encoding="ascii")
        openssl("req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", f"/CN={name}", "-keyout",
                name + ".key", "-out", name + ".csr", cwd=root)
        openssl("x509", "-req", "-in", name + ".csr", "-days", "2", "-CA", "ca.pem", "-CAkey", "ca.key",
                "-set_serial", str(i), "-out", name + ".pem", "-extfile", ext.name, cwd=root)
        openssl("verify", "-x509_strict", "-CAfile", "ca.pem", name + ".pem", cwd=root)
        fingerprint = openssl("x509", "-in", name + ".pem", "-outform", "DER", cwd=root)
        pins[name] = hashlib.sha256(fingerprint).hexdigest()
    openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj",
            "/CN=untrusted-ca", "-keyout", "untrusted.key", "-out", "untrusted.pem", cwd=root)
    return pins


def tls(root, name):
    return {"certificate": str(root / (name + ".pem")), "key": str(root / (name + ".key")),
            "trust": str(root / "ca.pem")}


def port_reservation():
    reserved = socket.socket()
    reserved.bind(("127.0.0.1", 0))
    return reserved


def https_request(root, port, route, body=None, name="coordinator", trust="ca", deadline=3):
    context = ssl.create_default_context(cafile=str(root / (trust + ".pem")))
    context.verify_flags |= ssl.VERIFY_X509_STRICT
    if name:
        context.load_cert_chain(str(root / (name + ".pem")), str(root / (name + ".key")))
    conn = http.client.HTTPSConnection("127.0.0.1", port, context=context, timeout=deadline)
    try:
        method = "GET" if body is None else "POST"
        conn.request(method, route, body=body, headers={"Content-Type": "application/json"})
        reply = conn.getresponse()
        return reply.status, json.loads(reply.read())
    finally:
        conn.close()


def rejected_tls(root, port, **options):
    try:
        https_request(root, port, "/v1/health", **options)
    except (ssl.SSLError, ConnectionError, http.client.RemoteDisconnected):
        return
    raise AssertionError("The TLS handshake unexpectedly allowed the request")


def stop(agent):
    agent.terminate()
    agent.communicate(timeout=5)


def start(root, path, port):
    agent = subprocess.Popen([APP, "agent", "serve", "--config", str(path)], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True)
    try:
        deadline = time.monotonic() + 8
        last_error = "no health response"
        while time.monotonic() < deadline:
            if agent.poll() is not None:
                out, err = agent.communicate()
                raise AssertionError((agent.returncode, out, err))
            try:
                status, _ = https_request(root, port, "/v1/health", deadline=0.5)
                if status == 200:
                    return agent
                last_error = f"HTTP {status}"
            except (OSError, http.client.HTTPException) as error:
                last_error = str(error)
            time.sleep(0.05)
        raise AssertionError(f"Agent did not become ready: {last_error}")
    except BaseException:
        stop(agent)
        raise


def init_reference(root, db, source, visual=False):
    output = root / (source.stem + ".drr")
    args = ("--visual",) if visual else ()
    registered = run("register", source, "--out", output, *args, token="Record saved")
    run("db", "import-reference", db, output, token="Imported reference")
    return re.search(r"Reference ID: ([0-9a-f]+)", registered).group(1)


def exercise(root):
    pins = credentials(root)
    db = root / "coordinator.sqlite3"
    run("db", "init", db)
    original = root / "original.txt"
    original.write_bytes(b"synthetic loopback content")
    sha = hashlib.sha256(original.read_bytes()).hexdigest()
    reference = init_reference(root, db, original)
    original.unlink()
    with closing(sqlite3.connect(db.as_uri() + "?mode=ro", uri=True)) as handle:
        assert handle.execute("PRAGMA user_version").fetchone() == (1,)
    config_path = root / "coordinator.json"
    settings = {"version": 1, "tls": tls(root, "coordinator"), "database": str(db),
                "reference": reference, "policy": "exact", "threshold": 0, "agents": []}
    active = {}
    fixtures = {}
    records = {}
    reserved = [port_reservation(), port_reservation()]
    ports = [held.getsockname()[1] for held in reserved]
    try:
        for i, name in enumerate(("agent-a", "agent-b")):
            folder = root / name / "shared"
            folder.mkdir(parents=True)
            known = folder / "known.txt"
            if name == "agent-a":
                known.write_bytes(b"synthetic loopback content")
            ledger = root / (name + ".sqlite3")
            run("db", "init", ledger)
            path = root / (name + ".json")
            cfg = {"version": 1, "id": name, "port": ports[i], "tls": tls(root, name),
                   "coordinator_pin": pins["coordinator"], "replay_database": str(ledger),
                   "scan_seconds": 5, "scopes": [{"id": "shared", "directory": str(folder),
                                                 "known": [str(known)]}]}
            config(path, cfg)
            settings["agents"].append({"id": name, "port": ports[i], "pin": pins[name], "scopes": ["shared"]})
            fixtures[name], records[name] = folder, path
            reserved[i].close()
            active[name] = start(root, path, ports[i])

        config(config_path, settings)
        decoder_text = "PNG/JPEG" if DECODERS == "1" else "exact only"
        ready = run("coordinator", "status", "--config", config_path, token=f"agent-a READY ({decoder_text})")
        assert f"agent-b READY ({decoder_text})" in ready
        rejected_tls(root, ports[0], name="unauthorized")
        rejected_tls(root, ports[0], name=None)
        rejected_tls(root, ports[0], trust="untrusted")
        original_pin = settings["agents"][0]["pin"]
        settings["agents"][0]["pin"] = pins["unauthorized"]
        config(config_path, settings)
        run("coordinator", "status", "--config", config_path, code=3, token="agent-a UNKNOWN")
        settings["agents"][0]["pin"] = original_pin
        settings["tls"]["trust"] = str(root / "untrusted.pem")
        config(config_path, settings)
        run("coordinator", "status", "--config", config_path, code=3, token="agent-a UNKNOWN")
        settings["tls"]["trust"] = str(root / "ca.pem")
        settings["agents"][0]["id"] = "wrong-enrollment"
        config(config_path, settings)
        run("coordinator", "status", "--config", config_path, code=3, token="identity")
        settings["agents"][0]["id"] = "agent-a"
        config(config_path, settings)

        # This enrolled-endpoint fixture accepts TLS and intentionally sends no HTTP response.
        # It is separate from the two production agent processes used for the scan assertions.
        with port_reservation() as silent:
            silent.listen(1)
            silent.settimeout(10)
            timeout_cfg = dict(settings, agents=[dict(settings["agents"][0], port=silent.getsockname()[1])])
            timeout_path = root / "timeout.json"
            config(timeout_path, timeout_cfg)
            done = threading.Event()
            connected = threading.Event()
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(str(root / "agent-a.pem"), str(root / "agent-a.key"))
            context.load_verify_locations(str(root / "ca.pem"))
            context.verify_mode = ssl.CERT_REQUIRED

            def withhold_response():
                connection, _ = silent.accept()
                with connection, context.wrap_socket(connection, server_side=True):
                    connected.set()
                    done.wait(10)

            worker = threading.Thread(target=withhold_response, daemon=True)
            worker.start()
            try:
                began = time.monotonic()
                run("coordinator", "status", "--config", timeout_path, code=3, token="agent-a UNKNOWN")
                elapsed = time.monotonic() - began
                assert connected.is_set() and 2 <= elapsed < 10, elapsed
            finally:
                done.set()
                worker.join(timeout=12)
            assert not worker.is_alive()

        message = {"version": 1, "agent": "agent-b", "scope": "shared", "request": secrets.token_hex(16),
                   "sent_ms": int(time.time() * 1000), "policy": "exact", "threshold": 0,
                   "fingerprint": {"id": reference, "sha256": sha, "algorithm": "", "perceptual": None}}
        route = "/v1/verify"
        assert https_request(root, ports[1], route, b"{")[0] == 400
        try:
            assert https_request(root, ports[1], route, b"x" * 17000)[0] == 413
        except (ConnectionResetError, ssl.SSLEOFError):
            pass  # The transport can close early without consuming the oversized body.
        assert https_request(root, ports[1], route, json.dumps(dict(message, version=2)))[1]["error"] == "UNSUPPORTED_VERSION"
        assert https_request(root, ports[1], route, json.dumps(dict(message, scope="unconfigured")))[0] == 403
        as_json = json.dumps(message)
        assert https_request(root, ports[1], route, as_json)[0] == 200
        assert https_request(root, ports[1], route, as_json)[0] == 409

        first = run("coordinator", "verify", "--config", config_path, code=2, token="agent-a/shared REMAINING")
        assert "Known exact" in first and "agent-b/shared VERIFIED_ABSENT" in first
        print("Baseline over mTLS: agent-a REMAINING (known exact), agent-b VERIFIED_ABSENT")

        stop(active.pop("agent-b"))
        time.sleep(0.03)
        outage = run("coordinator", "verify", "--config", config_path, code=2, token="agent-b/shared UNKNOWN")
        assert "agent-a/shared REMAINING" in outage
        print("After agent-b stopped: agent-a REMAINING, agent-b UNKNOWN")

        active["agent-b"] = start(root, records["agent-b"], ports[1])
        assert https_request(root, ports[1], route, as_json)[0] == 409
        (fixtures["agent-b"] / "renamed.txt").write_bytes(b"synthetic loopback content")
        time.sleep(0.03)
        restored = run("coordinator", "verify", "--config", config_path, code=2, token="CONFIRMED_REAPPEARANCE")
        assert "agent-b/shared REMAINING" in restored and "Newly discovered exact" in restored
        assert "no validated evidence" in restored
        print("Restart and restored copy: agent-b REMAINING, CONFIRMED_REAPPEARANCE with an evidence gap")
        time.sleep(0.03)
        repeat = run("coordinator", "verify", "--config", config_path, code=2, token="STILL_PRESENT")
        assert "CONFIRMED_REAPPEARANCE" not in repeat
        history = run("coordinator", "history", db, token="CONFIRMED_REAPPEARANCE")
        assert history.count("CONFIRMED_REAPPEARANCE") == 1
        with closing(sqlite3.connect(db.as_uri() + "?mode=ro", uri=True)) as handle:
            assert handle.execute("PRAGMA user_version").fetchone() == (2,)
            assert handle.execute("SELECT count(*) FROM remote_evidence").fetchone() == (8,)
        run("db", "references", db, token="References on page: 1")
        print("Reopened migrated SQLite: eight checks, one confirmed episode, local reference preserved")

        if DECODERS != "1":
            print("Visual network assertions skipped by optional exact-only configuration")
            return
        visual_reference = root / "visual.png"
        shutil.copyfile(Path(IMAGES) / "reference.png", visual_reference)
        visual_id = init_reference(root, db, visual_reference, visual=True)
        visual_reference.unlink()
        shutil.copyfile(Path(IMAGES) / "resized.png", fixtures["agent-a"] / "resized.png")
        shutil.copyfile(Path(IMAGES) / "compressed.jpg", fixtures["agent-b"] / "compressed.jpg")
        settings.update(reference=visual_id, policy="visual", threshold=8)
        config(config_path, settings)
        visual = run("coordinator", "verify", "--config", config_path, code=3, token="Possible visual")
        assert visual.count("Possible visual") == 2, visual
        assert "resized.png" in visual and "compressed.jpg" in visual
        assert "Distributed verification UNKNOWN" in visual
        print("Remote PNG and JPEG candidates: resized PNG and recompressed JPEG each returned UNKNOWN")
    finally:
        for held in reserved:
            held.close()
        for agent in active.values():
            stop(agent)


if __name__ == "__main__":
    APP, OPENSSL, IMAGES, BINARY_DIR, DECODERS = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="phase8-loopback-", dir=BINARY_DIR) as fixture:
        exercise(Path(fixture).absolute())
