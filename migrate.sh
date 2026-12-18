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
  bash migrate.sh current DATABASE
  bash migrate.sh history DATABASE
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
    current|history)
        [[ $# == 2 ]] || { usage >&2; exit 2; }
        database=$2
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

if [[ $1 == current || $1 == history ]]; then
    exec "$binary" "--$1" -- "$database"
fi

log=$(mktemp "$state.XXXXXX")
errors="$log.stderr"
snapshot=
cleanup() {
    rm -f -- "$log" "$errors"
    if [[ -n $snapshot ]]; then
        rm -rf -- "$snapshot"
    fi
}
trap cleanup EXIT
printf 'Database: %s\n' "$database" > "$log"
report_failure() {
    echo "$1" | tee -a "$log" >&2
    mv -f -- "$log" "$state"
    exit 1
}

[[ -f $database ]] || report_failure "Database file does not exist: $database"
directory=$(cd -- "$(dirname -- "$database")" && pwd) || report_failure "Cannot open database directory."
database="$directory/$(basename -- "$database")"
printf 'Database: %s\n' "$database" > "$log"
migrations="$root/migrations"
if [[ $1 == update && $# == 2 && -e "$root/.git" ]]; then
    echo "Fetching migrations from origin/main..."
    git -C "$root" fetch --no-tags origin refs/heads/main ||
        report_failure "Cannot fetch origin/main."
    revision=$(git -C "$root" rev-parse --verify 'FETCH_HEAD^{commit}') ||
        report_failure "Cannot resolve the fetched commit."
    snapshot=$(mktemp -d) || report_failure "Cannot create a temporary directory."
    git -C "$root" archive "$revision" migrations | tar -xf - -C "$snapshot" ||
        report_failure "Cannot extract migrations from $revision."
    migrations="$snapshot/migrations"
    echo "Migration source: $revision"
fi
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
