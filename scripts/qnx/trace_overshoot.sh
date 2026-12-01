#!/bin/sh
# trace_overshoot.sh - scenario S2 (8 spinning threads in "hungry", 2 ms every
# 10 ms) with the kernel event trace in ring mode, stopped at the first
# exhaustion whose overshoot is above a limit (default 1500 us, the registered
# P + R_cap, design 5.3). Decode with scripts/host/trace_decode.py --mark EXH.
#
#   sh /tmp/budgetd/scripts/trace_overshoot.sh [SECONDS] [LIMIT_US]
#
# Writes /tmp/evidence/overshoot/: trace.kev (when a window went over),
# events.log, watcher.txt (the exhaustion line that stopped it), run.txt.

. "${0%/*}/lib.sh"
secs=${1:-60}
limit=${2:-1500}
out=$ev_root/overshoot
rm -rf "$out"
mkdir -p "$out" || die "cannot make $out"
slay -f tracelogger > /dev/null 2>&1
rm -f /dev/shmem/overshoot.kev
start_budgetd
"$bin/budget" create hungry -w 10ms -b 2ms || die "create hungry"
(nohup tracelogger -r -w -k "${TRACE_K:-256}" -f /dev/shmem/overshoot.kev > "$out/tracelogger.txt" 2>&1 < /dev/null &)
sleep 2
"$bin/p14_tracectl" noclock
printf '%s\n' 'spawn 8 inherit { repeat forever { spin 10ms } }' > "$out/hog8.hog"
"$bin/budget" run -g hungry -- "$bin/hog" "$out/hog8.hog" > "$out/hog.txt" 2>&1 &
hp=$!
# The watcher: every exhaustion line; the first one over the limit stops the trace.
(
    n=0
    cat /dev/budget/events | while IFS= read -r line; do
        case $line in
        *event=exhausted*)
            n=$((n + 1))
            o=${line#*overshoot_us=}
            o=${o%% *}
            if [ "$o" -gt "$limit" ]; then
                "$bin/p14_tracectl" mark "EXH overshoot_us=$o after $n exhaustions: $line"
                "$bin/p14_tracectl" stop
                echo "$n exhaustions, then: $line" > "$out/watcher.txt"
                echo "$o" > "$out/over_us"
                exit 0
            fi
            ;;
        esac
    done
) &
wp=$!
i=0
while [ "$i" -lt "$secs" ] && kill -0 "$wp" 2> /dev/null; do
    sleep 1
    i=$((i + 1))
done
pidin -F '%a %b %n %J %I %L %O %p' > "$out/pidin.txt" 2>&1
if [ -s "$out/over_us" ]; then
    sleep 1
    cp /dev/shmem/overshoot.kev "$out/trace.kev"
    echo "trace_overshoot: overshoot $(cat "$out/over_us") us, trace kept ($(wc -c < "$out/trace.kev") bytes)"
else
    echo "trace_overshoot: no exhaustion over $limit us in $secs s"
fi
kill "$wp" 2> /dev/null
end_proc $(slay -p hog 2> /dev/null)
wait "$hp" 2> /dev/null
slay -f tracelogger > /dev/null 2>&1
stop_budgetd
rm -f /dev/shmem/overshoot.kev
exit 0
