"""REST authorization and persistence checks over real loopback HTTP."""
import json
import os
import shutil
import socket
import ssl
import sys
import threading
import time

from fixture import Fixture, tls_fixture


def exercise(fixture):
    fixture.enroll()
    saved = fixture.root / "approved.drr"
    fixture.run("register", fixture.input, "--out", saved)
    fixture.start_config["inputs"].append({"id": "approved-record", "kind": "record", "path": str(saved)})
    fixture.start_config["scopes"].append({"id": "unavailable", "directory": str(fixture.root / "absent-scope"),
                                           "known": []})
    fixture.start()
    page, headers, html = fixture.raw("/")
    assert page == 200 and b"DataRecall" in html
    assert "frame-ancestors 'none'" in headers["Content-Security-Policy"]
    assert "Access-Control-Allow-Origin" not in headers
    assert fixture.raw("/", headers={"Host": "untrusted.invalid"})[0] == 403
    assert fixture.raw("/", headers={"Origin": "http://untrusted.invalid"})[0] == 403
    assert fixture.raw("/", headers={"Sec-Fetch-Site": "cross-site"})[0] == 403
    assert fixture.raw("/assets/../dashboard.json")[0] in (400, 403, 404)
    assert fixture.raw("/assets/%2e%2e%2fcoordinator.json")[0] in (400, 403, 404)
    fixture.api("summary", expect=401)
    fixture.api("session", {"passcode": "incorrect"}, expect=401)
    fixture.login()
    assert fixture.api("summary")[0]["latest"] is None
    assert fixture.api("references")[0]["items"] == []
    assert fixture.api("lineage")[0]["nodes"] == []
    good = {"input": "demo-image", "name": "<img src=x onerror=alert(1)>", "visual": True}
    fixture.api("references", good, expect=403, csrf=False)
    fixture.api("references", dict(good, input="unspecified"), expect=403)
    fixture.api("references", dict(good, path=str(fixture.input)), expect=400)
    secret_headers = {"Origin": fixture.origin, "Content-Type": "application/json", "Cookie": fixture.cookie,
                      "X-DataRecall-CSRF": fixture.csrf}
    assert fixture.raw("/api/v1/references", json.dumps(good), {**secret_headers, "Origin": "http://invalid.local"})[0] == 403
    assert fixture.raw("/api/v1/references", '{"input":"x","input":"y"}', secret_headers)[0] == 400
    assert fixture.raw("/api/v1/references", "x" * 17000, secret_headers)[0] == 413
    reference = fixture.api("references", good, expect=201)[0]
    assert reference["perceptual"] and fixture.api("references")[0]["items"][0]["name"] == good["name"]
    imported = fixture.api("references", {"input": "approved-record", "name": "", "visual": False}, expect=201)[0]
    assert imported["id"] != reference["id"] and imported["sha256"] == reference["sha256"]
    fixture.api("references", {"input": "approved-record", "name": "", "visual": False}, expect=409)
    rid = reference["id"]
    fixture.submit("verify", rid, ["outside"], expect=403)
    fixture.api("jobs", {"operation": "verify", "reference": rid, "scopes": ["authorized"],
                         "policy": "exact", "threshold": 0, "confirmed": False}, expect=400)
    ghost = fixture.follow(fixture.submit("ghost", rid, ["authorized"], visual=True))["result"]
    assert ghost["scopes"][0]["exact"][0]["known"] and ghost["scopes"][0]["visual"][0]["distance"] <= 8
    assert fixture.api("summary")[0]["latest"] is None
    fixture.exact.unlink()
    fixture.visual.unlink()
    absence = fixture.follow(fixture.submit("verify", rid, ["authorized"]))["result"]
    assert absence["saved"] and absence["state"] == "VERIFIED_ABSENT"
    assert absence["verified_scope_percent"] == 100
    time.sleep(.03)
    shutil.copyfile(fixture.input, fixture.rename)
    present = fixture.follow(fixture.submit("verify", rid, ["authorized", "unavailable"]))["result"]
    assert present["remaining"] == 1 and present["unknown"] == 1
    assert present["scopes"][0]["event"]["type"] == "CONFIRMED_REAPPEARANCE"
    assert fixture.api("events")[0]["items"][0]["id"] == present["scopes"][0]["id"]
    graph = fixture.api("lineage")[0]
    assert {"reference", "scope", "exact", "reappearance"} <= {node["type"] for node in graph["nodes"]}
    assert all(edge["relation"] in {"exact match", "reference checked", "observed in scope"} for edge in graph["edges"])
    exported, headers = fixture.api("report?format=json&id=" + present["id"])
    assert exported["remaining"] == 1 and headers["Content-Disposition"].startswith("attachment;")
    status = fixture.follow(fixture.submit("status"))
    assert status["status"] == "completed" and fixture.api("agents")[0][0]["health"]["status"].startswith("READY")
    cfg = fixture.api("scopes")[0]
    if os.environ.get("DATARECALL_EXPECT_REMOTE_DEADLINE") == "1":
        assert cfg["remote_verification"], "Release verification requires the bounded remote transport"
    remote_id = None
    if cfg["remote_verification"]:
        remote = fixture.follow(fixture.submit("remote", rid, ["demo-agent/demo-scope"]))["result"]
        assert remote["state"] == "VERIFIED_ABSENT"
        remote_id = remote["id"]
        assert fixture.api("reports")[0]["latest_remote"] == remote_id
        assert fixture.api("report?id=" + remote_id)[0]["state"] == "VERIFIED_ABSENT"
        assert fixture.api("history?source=remote")[0]["items"][0]["agent"] == "demo-agent"
    else:
        fixture.submit("remote", rid, ["demo-agent/demo-scope"], expect=409)
    fixture.stop_agent()
    if cfg["remote_verification"]:
        offline = fixture.follow(fixture.submit("remote", rid, ["demo-agent/demo-scope"]))["result"]
        assert offline["state"] == "UNKNOWN"

    # Enrolled TLS peer holds open a real connection without replying. A second
    # explicitly submitted job can be cancelled deterministically while queued.
    with socket.socket() as held:
        held.bind(("127.0.0.1", 0))
        held.listen(1)
        coordinator = fixture.root / "coordinator.json"
        replacement = json.loads(coordinator.read_text(encoding="utf-8"))
        replacement["agents"][0]["port"] = held.getsockname()[1]
        fixture.stop()
        fixture.port = fixture.free_port()
        fixture.origin = f"http://127.0.0.1:{fixture.port}"
        fixture.start_config["port"] = fixture.port
        tls_fixture.config(coordinator, replacement)
        fixture.start()
        fixture.login()
        held.settimeout(8)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(str(fixture.root / "agent-a.pem"), str(fixture.root / "agent-a.key"))
        context.load_verify_locations(str(fixture.root / "ca.pem"))
        context.verify_mode = ssl.CERT_REQUIRED
        connected = threading.Event()
        released = threading.Event()

        def no_reply():
            sock, _ = held.accept()
            with sock, context.wrap_socket(sock, server_side=True):
                connected.set()
                released.wait(8)

        worker = threading.Thread(target=no_reply, daemon=True)
        worker.start()
        try:
            started = time.monotonic()
            transport = fixture.submit("status")
            assert connected.wait(5)
            queued = fixture.submit("verify", rid, ["authorized"])
            fixture.api("cancel", {"id": queued})
            assert fixture.follow(transport)["status"] == "completed"
            assert 2 <= time.monotonic() - started < 10
            assert fixture.follow(queued)["status"] == "cancelled"
            agent = fixture.api("agents")[0][0]
            assert agent["health"]["status"].startswith("UNKNOWN")
        finally:
            released.set()
            worker.join(timeout=9)
        assert not worker.is_alive()

    fixture.api("logout", {})
    fixture.api("summary", expect=401)
    fixture.stop()
    fixture.port = fixture.free_port()
    fixture.origin = f"http://127.0.0.1:{fixture.port}"
    fixture.start_config["port"] = fixture.port
    fixture.start()
    fixture.login()
    assert fixture.api("summary")[0]["latest"]["id"] == present["id"]
    assert fixture.api("events")[0]["items"][0]["event"]["type"] == "CONFIRMED_REAPPEARANCE"
    if remote_id:
        reopened, _ = fixture.api("report?id=" + remote_id)
        assert reopened["state"] == "VERIFIED_ABSENT" and reopened["scopes"][0]["agent"] == "demo-agent"
        latest = fixture.api("reports")[0]["latest_remote"]
        assert fixture.api("report?id=" + latest)[0]["state"] == "UNKNOWN"
        print("Authenticated distributed reports persisted across restart with verified-absent and unknown scope evidence.")

    for _ in range(8):
        fixture.api("session", {"passcode": "wrong"}, expect=401)
    fixture.api("session", {"passcode": "wrong"}, expect=429)
    print("REST exercised registration and import, exact and visual copies, scoped persistence, real TLS health, timeout, cancellation and restart.")


if __name__ == "__main__":
    with Fixture(*sys.argv[1:]) as test:
        exercise(test)
