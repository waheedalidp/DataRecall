"""Create a reproducible archive of the already-tested Release executable."""
import argparse
from datetime import datetime, timezone
import gzip
from hashlib import sha256
from io import BytesIO
import json
import re
from pathlib import Path
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ("reference.png", "resized.png", "compressed.jpg")
EXAMPLES = ("phase8-agent.example.json", "phase8-coordinator.example.json",
            "phase9-dashboard.example.json")


def digest(data):
    return sha256(data).hexdigest()


def write_archive(path, entries, epoch):
    if path.suffix == ".zip":
        stamp = datetime.fromtimestamp(max(epoch, 315532800), timezone.utc).timetuple()[:6]
        with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as output:
            for name, (data, mode) in sorted(entries.items()):
                member = zipfile.ZipInfo(name, stamp)
                member.create_system = 3
                member.external_attr = mode << 16
                member.compress_type = zipfile.ZIP_DEFLATED
                output.writestr(member, data, compresslevel=9)
    else:
        with path.open("wb") as output, gzip.GzipFile(filename="", mode="wb", fileobj=output, mtime=epoch) as archive:
            with tarfile.open(mode="w", fileobj=archive, format=tarfile.USTAR_FORMAT) as tar:
                for name, (data, mode) in sorted(entries.items()):
                    member = tarfile.TarInfo(name)
                    member.size, member.mode, member.mtime = len(data), mode, epoch
                    tar.addfile(member, BytesIO(data))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=("Windows-x64", "Linux-x64"), required=True)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--epoch", type=int, required=True)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--dependency", action="append", default=[])
    parser.add_argument("--runtime", type=Path, action="append", default=[])
    args = parser.parse_args()
    if not re.fullmatch(r"[0-9a-f]{40}", args.commit) or not 0 <= args.epoch < 2 ** 32:
        parser.error("Expected a full source commit and valid archive timestamp")
    windows = args.platform == "Windows-x64"
    binary = "datarecall.exe" if windows else "datarecall"
    bundle = {}

    def add(name, file, mode=0o644):
        bundle["DataRecall/" + name] = (file.read_bytes(), mode)

    add(binary, args.binary, 0o755)
    if windows:
        if {path.name.lower() for path in args.runtime} != {"libcrypto-3-x64.dll", "libssl-3-x64.dll"}:
            parser.error("Windows release requires the two matching OpenSSL x64 runtime DLLs")
        for path in args.runtime:
            add(path.name.lower(), path)
        for name in ("Start-DataRecall.cmd", "Start-DataRecall.ps1"):
            add(name, ROOT / "packaging" / name)
    else:
        if args.runtime:
            parser.error("Linux release uses distribution runtime packages")
        add("Start-DataRecall.sh", ROOT / "packaging" / "Start-DataRecall.sh", 0o755)
    for name in FIXTURES:
        add("demo-fixtures/" + name, ROOT / "tests/ghost/fixtures" / name)
    for name in EXAMPLES:
        add("examples/" + name, ROOT / "docs/examples" / name)
    for name in ("USER_GUIDE.md", "DEMONSTRATION_GUIDE.md", "SECURITY_AND_LIMITATIONS.md"):
        add(name, ROOT / "docs/final" / name)
    for name in ("THIRD_PARTY_NOTICES.md", "CHANGELOG.md"):
        add(name, ROOT / name)
    for path in sorted((ROOT / "packaging/licenses").glob("*.txt")):
        add("licenses/" + path.name, path)
    metadata = {"version": "1.0.0", "channel": "release-candidate", "platform": args.platform,
                "configuration": "Release", "commit": args.commit, "binary_sha256": digest(args.binary.read_bytes()),
                "dependencies": args.dependency}
    bundle["DataRecall/BUILD-INFO.json"] = ((json.dumps(metadata, sort_keys=True, indent=2) + "\n").encode(), 0o644)
    args.out.mkdir(parents=True, exist_ok=True)
    suffix = ".zip" if windows else ".tar.gz"
    archive = args.out / ("DataRecall-v1.0.0-" + args.platform + suffix)
    write_archive(archive, bundle, args.epoch)
    checksum = digest(archive.read_bytes())
    archive.with_name(archive.name + ".sha256").write_text(f"{checksum}  {archive.name}\n", encoding="ascii")
    print(f"{archive.name} {archive.stat().st_size} bytes SHA-256 {checksum}")


if __name__ == "__main__":
    main()
