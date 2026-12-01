#!/bin/sh
# cost.sh - budgetd's CPU use per tick, for comparing two builds (design 11).
#
#   BUDGETD_BIN=/tmp/budgetd/bin/budgetd_old sh cost.sh [GROUPS [REPS [SECS]]]
#
# One run: GROUPS groups (2 ms in 100 ms, one single-thread hog each), the
# loop and canary next to them, and budgetd's utime from `pidin times` read
# 5 s after the start and SECS seconds later (default 30). Prints one line
# per run: CPU used as a share of one CPU, and the canary's skipped ticks in
# the same seconds. A run with skipped ticks was stalled by the host, and the
# stall is counted as CPU time by the guest's accounting, so compare the runs
# with none (or the lowest values) and not the mean.
#
# Results go to /tmp/evidence/cost/<label>/<rep>/, label = basename of the binary.

. "${0%/*}/lib.sh"
ng=${1:-1}
reps=${2:-5}
secs=${3:-30}
BUDGETD_BIN=${BUDGETD_BIN:-$bin/budgetd}
label=${BUDGETD_BIN##*/}
j0_load

rep=1
while [ "$rep" -le "$reps" ]; do
    out=$ev_root/cost/$label/$ng-$rep
    rm -rf "$out"
    mkdir -p "$out" || die "cannot make $out"
    printf '%s\n' 'repeat forever { spin 10ms }' > "$out/hog1.hog"
    start_budgetd
    chs=
    k=1
    while [ "$k" -le "$ng" ]; do
        "$bin/budget" create "g$k" -w 100ms -b 2ms || die "create g$k"
        "$bin/budget" run -g "g$k" -- "$bin/hog" "$out/hog1.hog" > /dev/null 2>&1 &
        chs="$chs $!"
        k=$((k + 1))
    done
    start_loop $((secs + 10))
    sleep 5
    pidin -p "$bd" times > "$out/times_start.txt" 2>&1
    sleep "$secs"
    pidin -p "$bd" times > "$out/times_end.txt" 2>&1
    wait_loop
    end_proc $(slay -p hog 2> /dev/null)
    # Word splitting is wanted: one pid per chain.
    wait $chs 2> /dev/null
    stop_budgetd
    u0=$(awk 'END {print $(NF-3)}' "$out/times_start.txt")
    u1=$(awk 'END {print $(NF-3)}' "$out/times_end.txt")
    set -- $(canary_stats)
    echo "$label groups=$ng rep=$rep cpu=$(echo "$u0 $u1 $secs" | awk '{printf "%.2f%%", ($2 - $1) / $3 * 100}') canary_skipped_ticks=$3"
    rep=$((rep + 1))
done
