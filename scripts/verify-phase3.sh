#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
output_dir=${1:-build/phase3}
if (( $# > 0 )); then
    shift
fi
flags=(-std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
includes=(-Isrc/core_dsa -Isrc/cryptography -Isrc/file_scanning -Itests/dsa)
pkg-config --atleast-version=3.0 libcrypto || {
    printf 'Phase 3 requires OpenSSL 3 development files and pkg-config.\n' >&2
    exit 1
}
read -r -a crypto_flags <<< "$(pkg-config --cflags libcrypto)"
read -r -a crypto_libs <<< "$(pkg-config --libs libcrypto)"
mkdir -p -- "$output_dir"
output_dir=$(cd -- "$output_dir" && pwd -P)
export TMPDIR="$output_dir"

./scripts/verify-phase2.sh "$output_dir/baseline" "$@"
sources=(src/cryptography/sha256.cpp src/file_scanning/local_entry.cpp
         src/file_scanning/file_scanner.cpp)
objects=("$output_dir/baseline/"*.o)
for source in "${sources[@]}"; do
    object="$output_dir/$(basename -- "${source%.cpp}").o"
    g++ "${flags[@]}" "$@" "${includes[@]}" "${crypto_flags[@]}" -c "$source" -o "$object"
    objects+=("$object")
done
g++ "${flags[@]}" "$@" "${includes[@]}" -DDATARECALL_HAS_SCANNER \
    src/main.cpp src/file_scanning/scan_cli.cpp "${objects[@]}" "${crypto_libs[@]}" \
    -o "$output_dir/datarecall"
for suite in sha256 file_scanner; do
    g++ "${flags[@]}" "$@" "${includes[@]}" "tests/scanner/test_$suite.cpp" \
        "${objects[@]}" "${crypto_libs[@]}" -o "$output_dir/test_$suite"
    (cd -- "$output_dir" && "./test_$suite")
    printf 'PASS %s\n' "$suite"
done

python3 - "$output_dir/datarecall" <<'PY'
import pathlib
import re
import subprocess
import sys
import tempfile

app = sys.argv[1]
def run(*args):
    return subprocess.run([app, *args], capture_output=True, text=True, timeout=10)

welcome = run()
expected = "DataRecall\nDeleted Doesn't Always Mean Gone.\n\nWelcome to DataRecall.\n"
assert (welcome.returncode, welcome.stdout, welcome.stderr) == (0, expected, ""), welcome

with tempfile.TemporaryDirectory(prefix="scanner-cli-") as folder:
    root = pathlib.Path(folder)
    (root / "nested").mkdir()
    (root / "example.txt").write_bytes(b"abc")
    (root / "nested" / "copy.bin").write_bytes(b"abc")
    result = run("scan", folder)
    digest = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    assert result.returncode == 0 and not result.stderr, result
    for token in (
        "Files discovered: 2", "Files fingerprinted: 2", "Unreadable or skipped files: 0",
        "Unreadable or skipped entries: 0",
        digest, '"example.txt"', '"nested/copy.bin"', "Identical fingerprint groups:",
        "Scan status: COMPLETE",
    ):
        assert token in result.stdout, result.stdout
    assert re.search(r"Elapsed: \d+\.\d{3} ms", result.stdout), result.stdout

    missing = run("scan", str(root / "missing"))
    assert missing.returncode == 2 and missing.stderr and "INCOMPLETE" in missing.stdout, missing
    usage = run("scan")
    assert usage.returncode == 1 and "Usage:" in usage.stderr, usage
print("PASS scanner CLI and scanner-enabled welcome screen")
PY
