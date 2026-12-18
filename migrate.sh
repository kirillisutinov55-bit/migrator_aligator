#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
binary=${MIGRATOR_BIN:-"$root/build/bin/sqlite-migrator"}
if [[ ! -x "$binary" && -x "$binary.exe" ]]; then
    binary="$binary.exe"
fi
state="$root/.last-migration"

usage() {
    cat <<'HELP'
Usage:
  bash migrate.sh update DATABASE [--local]
  bash migrate.sh to VERSION DATABASE
  bash migrate.sh last
HELP
}

case ${1:-} in
    update)
        [[ $# == 2 || ( $# == 3 && $3 == --local ) ]] || { usage >&2; exit 2; }
        database=$2
        options=()
        ;;
    to)
        [[ $# == 3 ]] || { usage >&2; exit 2; }
        database=$3
        options=(--to "$2")
        ;;
    last)
        [[ $# == 1 ]] || { usage >&2; exit 2; }
        if [[ -s "$state" ]]; then
            cat -- "$state"
        fi
        exit 0
        ;;
    ''|-h|--help)
        usage
        exit 0
        ;;
    *)
        usage >&2
        exit 2
        ;;
esac

if [[ ! -x "$binary" ]]; then
    echo "Build sqlite-migrator first (see README.md): $binary" >&2
    exit 1
fi

if command -v cygpath >/dev/null 2>&1; then
    qt_root=${QT_ROOT:-/c/Qt}
    export PATH="$qt_root/6.11.2/mingw_64/bin:$qt_root/Tools/mingw1310_64/bin:$PATH"
fi

database="$(cd -- "$(dirname -- "$database")" && pwd)/$(basename -- "$database")"
snapshot=
migrations="$root/migrations"
if [[ $1 == update && $# == 2 && -e "$root/.git" ]]; then
    echo "Fetching migrations from origin/main..."
    git -C "$root" fetch --no-tags origin refs/heads/main
    revision=$(git -C "$root" rev-parse --verify 'FETCH_HEAD^{commit}')
    snapshot=$(mktemp -d)
    trap 'rm -rf -- "$snapshot"' EXIT
    git -C "$root" archive "$revision" migrations | tar -xf - -C "$snapshot"
    migrations="$snapshot/migrations"
    echo "Migration source: $revision"
fi
log=$(mktemp "$state.XXXXXX")
errors="$log.stderr"
trap 'rm -f -- "$log" "$errors"; if [[ -n ${snapshot:-} ]]; then rm -rf -- "$snapshot"; fi' EXIT
printf 'Database: %s\n' "$database" > "$log"
status=0
"$binary" "$database" "$migrations" "${options[@]}" 2>"$errors" | tee -a "$log" || status=$?
if (( status != 0 )); then
    cat -- "$errors" >&2
    cat -- "$errors" >> "$log"
elif ! grep -q '^Applied ' "$log"; then
    : > "$log"
fi
mv -f -- "$log" "$state"
exit "$status"
