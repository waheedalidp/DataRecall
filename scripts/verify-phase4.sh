#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."

output_dir=${1:-build/phase4}
if (( $# > 0 )); then
    shift
fi
mkdir -p -- "$output_dir"
output_dir=$(cd -- "$output_dir" && pwd -P)
export TMPDIR="$output_dir"
flags=(-std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
includes=(-Isrc/core_dsa -Isrc/cryptography -Isrc/file_scanning -Isrc/ghost_copy_detection -Itests/dsa)
read -r -a libs <<< "$(pkg-config --libs libcrypto)"
read -r -a crypto_flags <<< "$(pkg-config --cflags libcrypto)"
decode=()
required=()
if [[ ${DATARECALL_REQUIRE_IMAGE_DECODERS:-0} == 1 ]]; then
    required=(-DDATARECALL_REQUIRE_IMAGE_DECODERS)
fi
if pkg-config --exists 'libpng >= 1.6' libjpeg; then
    read -r -a decode <<< "$(pkg-config --cflags libpng libjpeg)"
    decode+=(-DDATARECALL_PNG_JPEG)
    read -r -a image_libs <<< "$(pkg-config --libs libpng libjpeg)"
    libs+=("${image_libs[@]}")
elif (( ${#required[@]} )); then
    printf 'PNG/JPEG decoding is required. Provide libpng and libjpeg-turbo development files.\n' >&2
    exit 1
fi
./scripts/verify-phase3.sh "$output_dir/phase3" "$@"
g++ "${flags[@]}" "$@" -Isrc/core_dsa -Itests/dsa src/core_dsa/bk_tree.cpp tests/ghost/test_bk_tree.cpp \
    -o "$output_dir/test_bk_tree"
"$output_dir/test_bk_tree"
printf 'PASS bk_tree\n'
objects=("$output_dir/phase3/baseline/"*.o "$output_dir/phase3/"*.o)
sources=(src/core_dsa/bk_tree.cpp src/ghost_copy_detection/{copy_search,image_decode,perceptual_hash,reference_record}.cpp)
for source in "${sources[@]}"; do
    object="$output_dir/$(basename -- "${source%.cpp}").o"
    g++ "${flags[@]}" "$@" "${includes[@]}" "${crypto_flags[@]}" "${decode[@]}" -c "$source" -o "$object"
    objects+=("$object")
done
for suite in perceptual_hash copy_search; do
    g++ "${flags[@]}" "$@" "${includes[@]}" "${required[@]}" "tests/ghost/test_$suite.cpp" "${objects[@]}" \
        "${libs[@]}" -o "$output_dir/test_$suite"
    fixtures="$PWD/tests/ghost/fixtures"
    (cd -- "$output_dir" && "./test_$suite" "$fixtures")
    printf 'PASS %s\n' "$suite"
done
g++ "${flags[@]}" "$@" "${includes[@]}" -DDATARECALL_HAS_SCANNER -DDATARECALL_HAS_GHOST_SEARCH \
    src/main.cpp src/file_scanning/scan_cli.cpp src/ghost_copy_detection/ghost_cli.cpp \
    "${objects[@]}" "${libs[@]}" -o "$output_dir/datarecall"
python3 - "$output_dir/datarecall" <<'PY'
from pathlib import Path
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory

with TemporaryDirectory(prefix='ghost-cli-') as sandbox:
    root = Path(sandbox)
    (root / 'first').mkdir()
    (root / 'second').mkdir()
    reference = root / 'reference.txt'
    known = root / 'first' / 'registered.txt'
    for file in (reference, known, root / 'second' / 'discovered.txt'):
        file.write_bytes(b'abc')
    result = run([argv[1], 'find-copies', reference, root / 'first', root / 'second',
                  str(root / 'first') + '/.',
                  root / 'missing', '--known', known, '--threshold', '8'],
                 text=True, capture_output=True, timeout=15)
    assert (result.returncode, result.stderr) == (2, ''), result
    assert result.stdout.count('EXACT_MATCH') == 2, result
    for token in ('known location', 'newly discovered location', 'Authorized locations checked: 4/4',
                  'Possible visual matches', 'UNKNOWN', 'Scan status: INCOMPLETE', 'Elapsed:'):
        assert token in result.stdout, result
    invalid = run([argv[1], 'find-copies', reference, root / 'first', '--threshold', '-1'],
                  text=True, capture_output=True, timeout=15)
    assert invalid.returncode == 1 and 'Usage:' in invalid.stderr, invalid
print('PASS find-copies CLI')
PY
