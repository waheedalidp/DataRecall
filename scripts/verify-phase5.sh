#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
output_dir=${1:-build/phase5}
if (( $# > 0 )); then shift; fi
mkdir -p -- "$output_dir"
output_dir=$(cd -- "$output_dir" && pwd -P)
export TMPDIR="$output_dir"
./scripts/verify-phase4.sh "$output_dir/phase4" "$@"

flags=(-std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
includes=(-Isrc/core_dsa -Isrc/cryptography -Isrc/file_scanning -Isrc/ghost_copy_detection
          -Isrc/deletion_verification -Itests/dsa)
read -r -a libs <<< "$(pkg-config --libs libcrypto)"
if pkg-config --exists 'libpng >= 1.6' libjpeg; then
    read -r -a image_libs <<< "$(pkg-config --libs libpng libjpeg)"
    libs+=("${image_libs[@]}")
fi
required=()
if [[ ${DATARECALL_REQUIRE_IMAGE_DECODERS:-0} == 1 ]]; then
    required=(-DDATARECALL_REQUIRE_IMAGE_DECODERS)
fi
objects=("$output_dir/phase4/phase3/baseline/"*.o "$output_dir/phase4/phase3/"*.o
         "$output_dir/phase4/"*.o)
g++ "${flags[@]}" "$@" "${includes[@]}" -c src/deletion_verification/deletion_verifier.cpp \
    -o "$output_dir/deletion_verifier.o"
objects+=("$output_dir/deletion_verifier.o")
for name in reference_record deletion_verifier; do
    g++ "${flags[@]}" "$@" "${includes[@]}" "${required[@]}" "tests/verification/test_$name.cpp" \
        "${objects[@]}" "${libs[@]}" -o "$output_dir/test_$name"
    fixtures="$PWD/tests/ghost/fixtures"
    (cd -- "$output_dir" && "./test_$name" "$fixtures")
    printf 'PASS %s\n' "$name"
done
g++ "${flags[@]}" "$@" "${includes[@]}" -DDATARECALL_HAS_SCANNER -DDATARECALL_HAS_GHOST_SEARCH \
    -DDATARECALL_HAS_VERIFICATION src/main.cpp src/file_scanning/scan_cli.cpp \
    src/ghost_copy_detection/ghost_cli.cpp src/deletion_verification/verification_cli.cpp \
    "${objects[@]}" "${libs[@]}" -o "$output_dir/datarecall"

python3 - "$output_dir/datarecall" <<'PY'
from pathlib import Path
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory

with TemporaryDirectory(prefix='phase5-cli-') as fixture:
    root = Path(fixture)
    source, copies, empty = (root / name for name in ('source', 'copies', 'empty'))
    for folder in (source, copies, empty):
        folder.mkdir()
    original = source / 'original.txt'
    renamed = copies / 'renamed.txt'
    record = root / 'saved.drr'
    original.write_bytes(b'abc')
    renamed.write_bytes(b'abc')
    def check(status, expected, *args):
        result = run([argv[1], *args], capture_output=True, text=True, timeout=15)
        assert result.returncode == status and expected in result.stdout + result.stderr, (
            'Unexpected synthetic CLI result', result.returncode, expected)
    check(0, 'Record saved', 'register', original, '--out', record)
    check(1, 'Cannot create reference record', 'register', original, '--out', record)
    original.unlink()
    check(3, 'Verification state: REMAINING', 'verify', record, source, copies)
    check(3, 'newly discovered', 'verify', record, copies)
    check(3, '(known)', 'verify', record, copies, '--known', renamed)
    check(0, 'Verification state: VERIFIED_ABSENT', 'verify', record, empty)
    check(2, 'Verification state: UNKNOWN', 'verify', record, root / 'missing')
    check(2, 'Verification state: UNKNOWN', 'verify', record, empty, '--policy', 'visual')
print('PASS registration and verification CLI')
PY
