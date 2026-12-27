#!/bin/sh
# RISC OS port, copyright David Sharp 2026
# Makes the release zip, build/openQ4-riscos-<version>.zip, on the Mac, after
#   the Meson build (docs/PLAN.md)  and   riscos/sdk.sh riscos/package.sh
# It's a RISC OS zip: file types travel in each entry's ARC0 extra field (tools/riscos_zip.py),
# so SparkFS, !SparkPlug or Info-ZIP's UnZip on RISC OS restore them. The name is
# <App>-riscos-<version>.zip, as packman/publish.py needs. Contents: the one !openQ4 at the top.
set -e
cd "$(dirname "$0")/.."
V=$(cat VERSION)
OUT=build/openQ4-riscos-$V.zip
M=build/release-manifest.txt
APP=build/riscos/app/!openQ4
grep -q "riscos\.$V\"" ${BUILD:-build/meson}/openq4_version_generated.h || {
    echo "the build's version isn't $V: run riscos/sdk.sh riscos/configure.sh, then build" >&2; exit 1; }
test -f "$APP/openQ4,e1f" || { echo "no $APP: run riscos/package.sh first" >&2; exit 1; }
# The packaged program must hold this version (a zip of an older package went out as 0.1.47 once),
# and a clean commit's (upstream's build-id header can lag a build: ninja once more if not).
grep -aq "riscos\.$V+g[0-9a-f]*\($\|[^.]\)" "$APP/openQ4,e1f" || grep -aq "riscos\.$V+g[0-9a-f]*\.dirty" "$APP/openQ4,e1f" || {
    echo "$APP/openQ4,e1f isn't version $V: rerun riscos/package.sh (after ninja)" >&2; exit 1; }
grep -aq "riscos\.$V+g[0-9a-f]*\.dirty" "$APP/openQ4,e1f" && echo "warning: the packaged program's version is a dirty or stale build (commit, ninja twice, package)" >&2

: > "$M"
# name,xxx -> "xxx  zip/name  source"; names with no suffix are data (ffd)
add() {   # add <source> <name in the zip>
    case "$1" in
    *,???) t=${1##*,}; n=${2%,???} ;;
    *) t=ffd; n=$2 ;;
    esac
    printf '%s  %s  %s\n' "$t" "$n" "$1" >> "$M"
}
find "$APP" -type f | sort | while read -r f; do
    add "$f" "!openQ4/${f#$APP/}"
done
python3 -I tools/riscos_zip.py "$OUT" "$M"
rm -f "$M"
ls -l "$OUT"
