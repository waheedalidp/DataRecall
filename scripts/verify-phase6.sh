#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
output_dir=${1:-build/phase6}
if (( $# > 0 )); then shift; fi
mkdir -p -- "$output_dir"
output_dir=$(cd -- "$output_dir" && pwd -P)
export TMPDIR="$output_dir"
./scripts/verify-phase5.sh "$output_dir/phase5" "$@"

flags=(-std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
includes=(-Isrc/core_dsa -Isrc/cryptography -Isrc/file_scanning -Isrc/ghost_copy_detection
          -Isrc/deletion_verification -Isrc/resurrection_detection -Itests/dsa -Itests/verification)
read -r -a crypto_flags <<< "$(pkg-config --cflags libcrypto)"
read -r -a libs <<< "$(pkg-config --libs libcrypto)"
if pkg-config --exists 'libpng >= 1.6' libjpeg; then
    read -r -a image_libs <<< "$(pkg-config --libs libpng libjpeg)"
    libs+=("${image_libs[@]}")
fi
phase4="$output_dir/phase5/phase4"
objects=("$phase4/phase3/baseline/"*.o "$phase4/phase3/"*.o "$phase4/"*.o
         "$output_dir/phase5/deletion_verifier.o")
for source in src/resurrection_detection/{observation_history,local_observation_store}.cpp; do
    object="$output_dir/$(basename -- "${source%.cpp}").o"
    g++ "${flags[@]}" "$@" "${includes[@]}" "${crypto_flags[@]}" -c "$source" -o "$object"
    objects+=("$object")
done
for name in observation_history local_observation_store; do
    g++ "${flags[@]}" "$@" "${includes[@]}" "tests/history/test_$name.cpp" "${objects[@]}" \
        "${libs[@]}" -o "$output_dir/test_$name"
    (cd -- "$output_dir" && "./test_$name")
    printf 'PASS %s\n' "$name"
done
g++ "${flags[@]}" "$@" "${includes[@]}" -DDATARECALL_HAS_SCANNER -DDATARECALL_HAS_GHOST_SEARCH \
    -DDATARECALL_HAS_VERIFICATION -DDATARECALL_HAS_HISTORY src/main.cpp src/file_scanning/scan_cli.cpp \
    src/ghost_copy_detection/ghost_cli.cpp src/deletion_verification/verification_cli.cpp \
    src/resurrection_detection/history_cli.cpp "${objects[@]}" "${libs[@]}" -o "$output_dir/datarecall"

python3 - "$output_dir/datarecall" <<'PY'
from pathlib import Path
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory

with TemporaryDirectory(prefix='phase6-cli-') as fixture:
    root = Path(fixture)
    scope = root / 'scope'
    scope.mkdir()
    original = scope / 'original.txt'
    original.write_bytes(b'abc')
    reference = root / 'reference.drr'
    history = root / 'timeline.drh'

    def check(token, *args):
        result = run([argv[1], *args], capture_output=True, text=True, timeout=20)
        assert result.returncode == 0 and token in result.stdout, (result.returncode, token)
        return result.stdout

    check('Record saved', 'register', original, '--out', reference, '--remember-path')
    original.unlink()
    check('State: VERIFIED_ABSENT', 'observe', reference, scope, '--history', history)
    original.write_bytes(b'abc')
    (scope / 'renamed.txt').write_bytes(b'abc')
    check('Event: CONFIRMED_REAPPEARANCE', 'observe', reference, scope, '--history', history)
    check('Event: STILL_PRESENT', 'observe', reference, scope, '--history', history)
    check('Stored observations: 3', 'history', history)
    summary = check('Event: STILL_PRESENT', 'events', history)
    assert summary.count('Event: CONFIRMED_REAPPEARANCE') == 1
print('PASS observation history CLI')
PY
