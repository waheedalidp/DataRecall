"""Synthetic fixtures shared by the REST and browser integration suites."""
from contextlib import AbstractContextManager, ExitStack
import http.client
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "networking"))
import loopback_test as tls_fixture


class Fixture(AbstractContextManager):
    def __init__(self, app, openssl, images, directory):
        self.stack = ExitStack()
        self.root = Path(self.stack.enter_context(tempfile.TemporaryDirectory(prefix="phase9-", dir=directory))).absolute()
        self.app, self.images = app, Path(images)
        tls_fixture.APP = app
        tls_fixture.OPENSSL = openssl
        self.database = self.root / "dashboard.sqlite3"
        self.input = self.root / "reference.png"
        self.scope = self.root / "authorized"
        self.scope.mkdir()
        self.remote = self.root / "agent-scope"
        self.remote.mkdir()
        self.exact = self.scope / ('<img src=x onerror=alert(1)>.png' if os.name != "nt" else "known-copy.png")
        self.visual = self.scope / "resized.png"
        self.rename = self.scope / "restored.png"
        shutil.copyfile(self.images / "reference.png", self.input)
        shutil.copyfile(self.input, self.exact)
        shutil.copyfile(self.images / "resized.png", self.visual)
        self.config = self.root / "demo.dashboard.json"
        self.port = self.free_port()
        self.origin = f"http://127.0.0.1:{self.port}"
        self.start_config = {"version": 1, "database": str(self.database), "port": self.port,
                             "inputs": [{"id": "demo-image", "path": str(self.input), "kind": "file"}],
                             "scopes": [{"id": "authorized", "directory": str(self.scope), "known": [str(self.exact)]}],
                             "coordinator": None}
        self.process = None
        self.agent = None
        self.cookie = None
        self.csrf = None
        self.stack.callback(self.stop)
        self.stack.callback(self.stop_agent)

    def __exit__(self, *exc):
        return self.stack.__exit__(*exc)

    @staticmethod
    def free_port():
        with tls_fixture.port_reservation() as sock:
            return sock.getsockname()[1]

    def run(self, *args):
        result = subprocess.run([self.app, *map(str, args)], capture_output=True, text=True, timeout=20)
        assert result.returncode == 0, (args[0], result.returncode, result.stderr)
        return result.stdout

    def enroll(self):
        pins = tls_fixture.credentials(self.root)
        self.agent_port = self.free_port()
        self.ledger = self.root / "agent.sqlite3"
        self.run("db", "init", self.ledger)
        path = self.root / "agent.json"
        tls_fixture.config(path, {"version": 1, "id": "demo-agent", "port": self.agent_port,
                                  "tls": tls_fixture.tls(self.root, "agent-a"),
                                  "coordinator_pin": pins["coordinator"], "replay_database": str(self.ledger),
                                  "scan_seconds": 2,
                                  "scopes": [{"id": "demo-scope", "directory": str(self.remote), "known": []}]})
        coordinator = self.root / "coordinator.json"
        tls_fixture.config(coordinator, {"version": 1, "tls": tls_fixture.tls(self.root, "coordinator"),
                                         "database": str(self.database), "reference": "a" * 32, "policy": "exact",
                                         "threshold": 0, "agents": [{"id": "demo-agent", "port": self.agent_port,
                                                                    "pin": pins["agent-a"], "scopes": ["demo-scope"]}]})
        self.start_config["coordinator"] = str(coordinator)
        self.agent = tls_fixture.start(self.root, path, self.agent_port)

    def stop_agent(self):
        if self.agent is not None:
            tls_fixture.stop(self.agent)
            self.agent = None

    def start(self):
        tls_fixture.config(self.config, self.start_config)
        kwargs = {"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP} if os.name == "nt" else {}
        self.process = subprocess.Popen([self.app, "dashboard", "serve", "--config", str(self.config)],
                                        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, **kwargs)
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            if self.process.poll() is not None:
                raise AssertionError(self.process.stderr.read())
            try:
                if self.raw("/")[0] == 200:
                    break
            except OSError:
                time.sleep(.05)
        else:
            raise AssertionError("Dashboard did not become ready")
        address = self.process.stdout.readline()
        assert address.startswith("Dashboard http://"), "Dashboard did not announce its loopback address"
        match = re.fullmatch(r"Dashboard passcode ([0-9a-f]{64})\s*", self.process.stdout.readline())
        assert match, "Dashboard did not announce a private passcode"
        self.passcode = match.group(1)
        self.cookie = self.csrf = None

    def stop(self):
        if self.process is None:
            return
        if self.process.poll() is None:
            if os.name == "nt":
                self.process.terminate()
            else:
                self.process.send_signal(signal.SIGINT)
        code = self.process.wait(timeout=8)
        _, error = self.process.communicate()
        self.process = None
        assert "Sanitizer" not in error, error
        if os.name != "nt":
            assert code == 0, error

    def raw(self, path, body=None, headers=None):
        connection = http.client.HTTPConnection("127.0.0.1", self.port, timeout=12)
        try:
            method = "GET" if body is None else "POST"
            connection.request(method, path, body=body, headers=headers or {})
            response = connection.getresponse()
            return response.status, dict(response.getheaders()), response.read()
        finally:
            connection.close()

    def api(self, path, payload=None, expect=200, cookie=True, csrf=True):
        request_headers = {}
        if cookie and self.cookie:
            request_headers["Cookie"] = self.cookie
        if payload is not None:
            request_headers.update({"Origin": self.origin, "Content-Type": "application/json"})
            if csrf and self.csrf:
                request_headers["X-DataRecall-CSRF"] = self.csrf
        status, headers, data = self.raw("/api/v1/" + path, None if payload is None else json.dumps(payload), request_headers)
        assert status == expect, (path, status, expect, data.decode(errors="replace"))
        assert headers.get("Cache-Control") == "no-store", headers
        return json.loads(data), headers

    def login(self):
        session, headers = self.api("session", {"passcode": self.passcode})
        secret = headers.get("Set-Cookie", "")
        assert "HttpOnly" in secret and "SameSite=Strict" in secret
        self.cookie = secret.split(";", 1)[0]
        self.csrf = session["csrf"]

    def follow(self, id):
        deadline = time.monotonic() + 45
        while time.monotonic() < deadline:
            job, _ = self.api("jobs?id=" + id)
            if job["status"] in ("completed", "cancelled", "failed"):
                return job
            time.sleep(.03)
        raise AssertionError("Timed out waiting for dashboard job")

    def submit(self, operation, reference="", scopes=None, visual=False, expect=202):
        job, _ = self.api("jobs", {"operation": operation, "reference": reference, "scopes": scopes or [],
                                    "policy": "visual" if visual else "exact", "threshold": 8 if visual else 0,
                                    "confirmed": True}, expect)
        return job.get("id")
