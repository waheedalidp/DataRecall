#!/usr/bin/env bash
set -euo pipefail
umask 077
launcher_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
app="$launcher_dir/datarecall"
if [[ ! -x "$app" ]]; then
    printf 'DataRecall executable is missing. Extract the entire archive first.\n' >&2
    exit 1
fi
case "${1:-}" in
    --demo)
        if [[ $# -lt 2 || $# -gt 3 || ! -d "$2" ]]; then
            printf 'Usage: %s --demo PRIVATE_PARENT_DIRECTORY [PORT]\n' "$0" >&2
            exit 2
        fi
        parent="$(cd -- "$2" && pwd -P)"
        demo="$(mktemp -d -- "$parent/datarecall-synthetic-XXXXXXXX")"
        "$app" dashboard prepare-demo "$demo" "$launcher_dir/demo-fixtures" "${3:-8765}"
        printf 'Synthetic workspace: %s\n' "$demo"
        config="$demo/synthetic.dashboard.json"
        ;;
    --config)
        if [[ $# -ne 2 || ! -f "$2" ]]; then
            printf 'Choose an existing private dashboard configuration.\n' >&2
            exit 2
        fi
        config="$2"
        ;;
    *)
        printf 'Usage: %s --demo PRIVATE_PARENT_DIRECTORY [PORT]\n       %s --config CONFIG\n' "$0" "$0" >&2
        exit 2
        ;;
esac
exec "$app" dashboard serve --config "$config"
