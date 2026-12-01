#!/bin/bash
# record_clips.sh - the demo clips of scripts/qnx/demo.sh, recorded with
# asciinema from the host (WSL Ubuntu), into video/clips/.
#
#   scripts/host/record_clips.sh [J0_NS [MODE...]]
#
# The guest must be up and deployed (scripts/host/guest.sh deploy). J0_NS is
# the loop's idle jitter from scenario S0 on this boot (demo.sh needs it for
# `budget bound`); default: the value in evidence/final/S0/j0_ns, else
# evidence/dev-2026-11-30b/S0/j0_ns. MODE defaults to hog cap restore status flood.
# Each clip: video/clips/<mode>.cast and the plain text of the same session
# in video/clips/<mode>.txt.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
j0=${1:-}
[ $# -gt 0 ] && shift
if [ -z "$j0" ]; then
    for f in evidence/final/S0/j0_ns evidence/dev-2026-11-30b/S0/j0_ns; do
        [ -s "$f" ] && { j0=$(cat "$f"); break; }
    done
fi
[ -n "$j0" ] || { echo "record_clips: no J0; pass it as the first argument" >&2; exit 1; }
modes=${*:-hog cap restore status flood}
mkdir -p video/clips
for m in $modes; do
    echo "record_clips: $m (J0 $j0 ns)"
    rm -f "video/clips/$m.cast"
    asciinema rec --quiet --cols 100 --rows 40 \
        -c "scripts/host/guest.sh ssh J0_NS=$j0 sh /tmp/budgetd/scripts/demo.sh $m" \
        "video/clips/$m.cast"
    asciinema cat "video/clips/$m.cast" | sed 's/\x1b\[[0-9;?]*[a-zA-Z]//g; s/\r$//' > "video/clips/$m.txt"
done
ls -l video/clips
