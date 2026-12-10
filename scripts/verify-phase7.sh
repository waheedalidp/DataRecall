#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
output_dir=${1:-build/phase7}
if (( $# > 0 )); then shift; fi
mkdir -p -- "$output_dir"
output_dir=$(cd -- "$output_dir" && pwd -P)
export TMPDIR="$output_dir"
if ! pkg-config --exists 'sqlite3 >= 3.37'; then
    printf 'Phase 7 verification requires SQLite 3.37 or later development files.\n' >&2
    exit 1
fi
./scripts/verify-phase6.sh "$output_dir/phase6" "$@"

flags=(-std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
includes=(-Isrc/core_dsa -Isrc/cryptography -Isrc/file_scanning -Isrc/ghost_copy_detection
          -Isrc/deletion_verification -Isrc/resurrection_detection -Isrc/database
          -Itests/dsa -Itests/verification -Itests/history)
read -r -a sqlite_flags <<< "$(pkg-config --cflags sqlite3)"
read -r -a libs <<< "$(pkg-config --libs libcrypto sqlite3)"
if pkg-config --exists 'libpng >= 1.6' libjpeg; then
    read -r -a image_libs <<< "$(pkg-config --libs libpng libjpeg)"
    libs+=("${image_libs[@]}")
fi
phase5="$output_dir/phase6/phase5"
phase4="$phase5/phase4"
objects=("$phase4/phase3/baseline/"*.o "$phase4/phase3/"*.o "$phase4/"*.o
         "$phase5/deletion_verifier.o" "$output_dir/phase6/"*.o)
for source in src/database/{sqlite_connection,sqlite_observation_store}.cpp; do
    object="$output_dir/$(basename -- "${source%.cpp}").o"
    g++ "${flags[@]}" "$@" "${includes[@]}" "${sqlite_flags[@]}" -c "$source" -o "$object"
    objects+=("$object")
done
g++ "${flags[@]}" "$@" "${includes[@]}" "${sqlite_flags[@]}" tests/database/test_database.cpp \
    "${objects[@]}" "${libs[@]}" -o "$output_dir/test_database"
(cd -- "$output_dir" && ./test_database)
printf 'PASS database store\n'

g++ "${flags[@]}" "$@" "${includes[@]}" "${sqlite_flags[@]}" \
    -DDATARECALL_HAS_SCANNER -DDATARECALL_HAS_GHOST_SEARCH -DDATARECALL_HAS_VERIFICATION \
    -DDATARECALL_HAS_HISTORY -DDATARECALL_HAS_DATABASE src/main.cpp src/file_scanning/scan_cli.cpp \
    src/ghost_copy_detection/ghost_cli.cpp src/deletion_verification/verification_cli.cpp \
    src/resurrection_detection/history_cli.cpp src/database/database_cli.cpp \
    "${objects[@]}" "${libs[@]}" -o "$output_dir/datarecall"

python3 - "$output_dir/datarecall" <<'PY'
from pathlib import Path
from re import search
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory
from time import sleep

with TemporaryDirectory(prefix='phase7-cli-') as fixture:
    root = Path(fixture)
    scope, private = root / 'scope', root / 'private'
    scope.mkdir()
    private.mkdir(mode=0o700)
    original = scope / 'original.txt'
    original.write_bytes(b'abc')
    reference, db = root / 'reference.drr', private / 'evidence.sqlite3'
    def check(token, *args):
        result = run([argv[1], *args], capture_output=True, text=True, timeout=20)
        assert result.returncode == 0 and token in result.stdout, (result.returncode, token, result.stderr)
        return result.stdout

    check('Database ready', 'db', 'init', db)
    registered = check('Record saved', 'register', original, '--out', reference)
    reference_id = search(r'Reference ID: ([0-9a-f]+)', registered).group(1)
    check('Imported reference', 'db', 'import-reference', db, reference)
    original.unlink()
    check('Verification state: VERIFIED_ABSENT', 'db', 'observe', db, reference_id, scope)
    sleep(0.02)
    (scope / 'renamed.txt').write_bytes(b'abc')
    check('Event: CONFIRMED_REAPPEARANCE', 'db', 'observe', db, reference_id, scope)
    sleep(0.02)
    check('Event: STILL_PRESENT', 'db', 'observe', db, reference_id, scope)
    check('References on page: 1', 'db', 'references', db)
    check('Observations on page: 3', 'db', 'history', db, '--reference', reference_id)
    check('Observations on page: 1', 'db', 'events', db)
    recovery = private / 'recovery.sqlite3'
    check('Private database backup created', 'db', 'backup', db, recovery)
    check('Event: CONFIRMED_REAPPEARANCE', 'db', 'events', recovery)
    legacy = root / 'legacy.drh'
    check('Saved observations: 1', 'observe', reference, scope, '--history', legacy)
    check('Imported observations: 1', 'db', 'import-history', db, legacy)
    check('Observations on page: 4', 'db', 'history', db)
print('PASS database CLI')
PY
