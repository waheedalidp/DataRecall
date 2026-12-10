"""Verify archive contents and run the extracted Release binary through its launcher."""
from contextlib import contextmanager
from hashlib import sha256
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "dashboard"))
from fixture import Fixture

WINDOWS = os.name == "nt"


def launcher(root, option, value, port=None):
    if WINDOWS:
        command = ["powershell.exe", "-NoProfile", "-File", str(root / "Start-DataRecall.ps1"),
                   "-DemoParent" if option == "demo" else "-Config", str(value)]
        if port is not None:
            command += ["-Port", str(port)]
        return command
    command = [str(root / "Start-DataRecall.sh"), "--" + option, str(value)]
    if port is not None:
        command.append(str(port))
    return command


def file_names():
    platform = {"datarecall.exe", "libcrypto-3-x64.dll", "libssl-3-x64.dll",
                "Start-DataRecall.ps1", "Start-DataRecall.cmd"} if WINDOWS else {"datarecall", "Start-DataRecall.sh"}
    return platform | {
        "BUILD-INFO.json", "CHANGELOG.md", "THIRD_PARTY_NOTICES.md", "USER_GUIDE.md",
        "DEMONSTRATION_GUIDE.md", "SECURITY_AND_LIMITATIONS.md", "demo-fixtures/reference.png",
        "demo-fixtures/resized.png", "demo-fixtures/compressed.jpg", "examples/phase8-agent.example.json",
        "examples/phase8-coordinator.example.json", "examples/phase9-dashboard.example.json",
        "licenses/OpenSSL-Apache-2.0.txt", "licenses/cpp-httplib-MIT.txt", "licenses/nlohmann-json-MIT.txt"
    }


def unpack(archive, dest):
    if WINDOWS:
        with zipfile.ZipFile(archive) as bundle:
            assert all(not item.is_dir() for item in bundle.infolist())
            names = bundle.namelist()
            assert set(names) == {"DataRecall/" + name for name in file_names()} and len(names) == len(set(names))
            for name in names:
                assert ".." not in PurePosixPath(name).parts
            bundle.extractall(dest)
    else:
        with tarfile.open(archive) as bundle:
            members = bundle.getmembers()
            assert len(members) == len(file_names())
            assert {item.name for item in members} == {"DataRecall/" + name for name in file_names()}
            assert all(item.isfile() for item in members)
            for member in members:
                path = dest / member.name
                path.parent.mkdir(parents=True, exist_ok=True)
                with bundle.extractfile(member) as stream, path.open("xb") as output:
                    shutil.copyfileobj(stream, output)
                path.chmod(member.mode)
    return dest / "DataRecall"


@contextmanager
def started(fixture, command):
    flags = {"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP} if WINDOWS else {}
    process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, text=True, **flags)
    try:
        ready = False
        for _ in range(200):
            if process.poll() is not None:
                raise AssertionError(f"Packaged startup failed: {process.stderr.read()}")
            try:
                if fixture.raw("/")[0] == 200:
                    ready = True
                    break
            except OSError:
                pass
            time.sleep(.05)
        assert ready, "Packaged dashboard did not start"
        while True:
            line = process.stdout.readline()
            assert line, "Missing startup passcode message"
            if line.startswith("Dashboard passcode "):
                fixture.passcode = line.split()[-1]
                break
        assert len(fixture.passcode) == 64
        fixture.login()
        yield
    finally:
        if process.poll() is None:
            try:
                process.send_signal(signal.CTRL_BREAK_EVENT if WINDOWS else signal.SIGINT)
                status = process.wait(timeout=6)
                if not WINDOWS:
                    assert status == 0, status
            except (OSError, subprocess.TimeoutExpired):
                if WINDOWS:
                    subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"], capture_output=True, check=False)
                    process.wait(timeout=8)
                else:
                    process.kill()
                    process.wait(timeout=8)
                    raise
        process.communicate()
        for _ in range(40):
            try:
                fixture.raw("/")
            except OSError:
                break
            time.sleep(.05)
        else:
            raise AssertionError("The packaged dashboard listener did not stop")


def exercise(archive, tested, temporary):
    assert archive.with_name(archive.name + ".sha256").read_text().split() == [
        sha256(archive.read_bytes()).hexdigest(), archive.name]
    bundle = unpack(archive, temporary)
    app = bundle / ("datarecall.exe" if WINDOWS else "datarecall")
    assert sha256(tested.read_bytes()).digest() == sha256(app.read_bytes()).digest()
    metadata = json.loads((bundle / "BUILD-INFO.json").read_bytes())
    assert metadata["binary_sha256"] == sha256(app.read_bytes()).hexdigest()
    assert metadata["configuration"] == "Release" and metadata["version"] == "1.0.0"
    if not WINDOWS:
        runtime = subprocess.run(["ldd", app], check=True, capture_output=True, text=True).stdout
        assert "not found" not in runtime
        for library in ("libsqlite3.so", "libcrypto.so", "libssl.so", "libpng16.so", "libjpeg.so"):
            assert library in runtime, runtime
    assert subprocess.check_output([app, "--version"], text=True).strip() == "DataRecall 1.0.0"
    demo_parent = temporary / "private demo parent"
    demo_parent.mkdir(mode=0o700)
    with Fixture(str(app), "", bundle / "demo-fixtures", temporary) as fixture:
        with started(fixture, launcher(bundle, "demo", demo_parent, fixture.port)):
            assert fixture.api("summary")[0]["reference_count"] == 0
            ref = fixture.api("references", {"input": "synthetic-photo", "name": "Synthetic demo photo",
                                              "visual": True}, expect=201)[0]
            rid = ref["id"]
            ghost = fixture.follow(fixture.submit("ghost", rid, ["archive", "visual"], visual=True))["result"]
            assert any(not match["known"] for scope in ghost["scopes"] for match in scope["exact"])
            assert sum(len(scope["visual"]) for scope in ghost["scopes"]) == 2
            report = fixture.follow(fixture.submit("verify", rid, ["archive", "clean", "unavailable-demo"]))["result"]
            assert (report["remaining"], report["absent"], report["unknown"]) == (1, 1, 1)
            parent = next(demo_parent.iterdir())
            copy = parent / "archive/renamed-copy.png"
            copy.unlink()
            time.sleep(.04)
            absent = fixture.follow(fixture.submit("verify", rid, ["archive"]))["result"]
            assert absent["state"] == "VERIFIED_ABSENT"
            shutil.copyfile(parent / "inputs/reference.png", copy)
            time.sleep(.04)
            restored = fixture.follow(fixture.submit("verify", rid, ["archive"]))["result"]
            assert restored["scopes"][0]["event"]["type"] == "CONFIRMED_REAPPEARANCE"
        fixture.port = fixture.free_port()
        fixture.origin = f"http://127.0.0.1:{fixture.port}"
        config = parent / "synthetic.dashboard.json"
        settings = json.loads(config.read_text(encoding="utf-8"))
        settings["port"] = fixture.port
        config.write_text(json.dumps(settings), encoding="utf-8")
        with started(fixture, launcher(bundle, "config", config)):
            persisted, headers = fixture.api("report?id=" + restored["id"] + "&format=json")
            assert persisted["remaining"] == 1 and headers["Content-Disposition"].startswith("attachment;")
            assert fixture.api("events")[0]["items"][0]["event"]["type"] == "CONFIRMED_REAPPEARANCE"
    print("Extracted launcher verified empty state, exact and visual detection, all three verification states, reappearance and restart.")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="phase10-package-", dir=sys.argv[3]) as scratch:
        exercise(Path(sys.argv[1]), Path(sys.argv[2]), Path(scratch))
