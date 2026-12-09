#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
output_dir=${1:-build/phase2}
if (( $# > 0 )); then
    shift
fi
structures=(queue doubly_linked_list hash_table graph general_tree priority_queue)
flags=(-std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
mkdir -p -- "$output_dir"
output_dir=$(cd -- "$output_dir" && pwd -P)
export TMPDIR="$output_dir"

objects=()
for structure in "${structures[@]}"; do
    object="$output_dir/$structure.o"
    g++ "${flags[@]}" "$@" -c "src/core_dsa/$structure.cpp" -o "$object"
    objects+=("$object")
done
for structure in "${structures[@]}"; do
    g++ "${flags[@]}" "$@" -Isrc/core_dsa "tests/dsa/test_$structure.cpp" \
        "${objects[@]}" -o "$output_dir/test_$structure"
done
g++ "${flags[@]}" "$@" src/main.cpp -o "$output_dir/datarecall"

passed=0
failed=0
for structure in "${structures[@]}"; do
    if "$output_dir/test_$structure"; then
        printf 'PASS %s\n' "$structure"
        passed=$((passed + 1))
    else
        printf 'FAIL %s\n' "$structure"
        failed=$((failed + 1))
    fi
done
printf 'DSA suites: %d passed, %d failed\n' "$passed" "$failed"

python3 - "$output_dir/datarecall" <<'PY'
import subprocess
import sys

result = subprocess.run([sys.argv[1]], capture_output=True, text=True, timeout=5)
expected = "DataRecall\nDeleted Doesn't Always Mean Gone.\n\nWelcome to DataRecall.\n"
if (result.returncode, result.stdout, result.stderr) != (0, expected, ""):
    sys.exit(f"FAIL Phase 1 smoke check: {result}")
print("PASS Phase 1 smoke check (exit status, stdout, stderr)")
PY
test "$failed" -eq 0
