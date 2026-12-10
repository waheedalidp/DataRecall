"""Exercise the release CLI's workspace and authorization boundaries."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

app, images, binary_dir = sys.argv[1:]


def run(*args):
    return subprocess.run([app, *map(str, args)], capture_output=True, text=True, timeout=10)


with tempfile.TemporaryDirectory(prefix="phase10-demo-", dir=binary_dir) as temporary:
    root = Path(temporary).absolute()
    demo = root / "fresh space"
    demo.mkdir(mode=0o700)
    assert run("--version").stdout.strip() == "DataRecall 1.0.0"
    bad_port = run("dashboard", "prepare-demo", demo, images, 80)
    assert bad_port.returncode != 0 and not list(demo.iterdir())
    result = run("dashboard", "prepare-demo", demo, images, 9876)
    assert result.returncode == 0, result.stderr
    settings = demo / "synthetic.dashboard.json"
    data = json.loads(settings.read_text(encoding="utf-8"))
    assert data["port"] == 9876 and Path(data["database"]).is_file()
    assert {item["id"] for item in data["scopes"]} == {"archive", "clean", "visual", "unavailable-demo"}
    reference = Path(data["inputs"][0]["path"])
    assert reference.read_bytes() == (demo / "archive/renamed-copy.png").read_bytes()
    original = settings.read_bytes()
    assert run("dashboard", "prepare-demo", demo, images, 9877).returncode != 0
    assert settings.read_bytes() == original
    config = demo / "unsafe.dashboard.json"
    data["scopes"][0]["directory"] = str(demo)
    config.write_text(json.dumps(data), encoding="utf-8")
    rejected = run("dashboard", "serve", "--config", config)
    assert rejected.returncode != 0 and "database must be outside" in rejected.stderr
    if os.name != "nt":
        alias = root / "linked"
        alias.symlink_to(demo, target_is_directory=True)
        assert run("dashboard", "prepare-demo", alias, images, 9876).returncode != 0
print("Version, synthetic directory guards, configuration rejection and no-overwrite demo preparation passed.")
