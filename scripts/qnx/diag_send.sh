#!/bin/sh
# diag_send.sh - one attack program under the S11 (c) setup with a watcher on
# the server and the hog (probes/p10_watch.c), to see what a late loop was
# waiting for.
#
#   sh /tmp/budgetd/scripts/diag_send.sh PROGRAM.hog [SECONDS]
#
# Writes /tmp/evidence/diag/: loop.csv, events.log, watch.txt (T0 line, then
# one line per priority or state change of the server's and the hog's
# threads, times in ms since T0), bound.txt and verdict.txt. Needs scenario S0
# on this boot (or J0_NS).

. "${0%/*}/lib.sh"
prog=${1:?usage: diag_send.sh PROGRAM.hog [SECONDS]}
secs=${2:-8}
out=$ev_root/diag
rm -rf "$out"
mkdir -p "$out" || die "cannot make $out"
cp "$prog" "$out/prog.hog"
j0_load
start_budgetd
sp=
for s in $(grep -v '^[[:space:]]*#' "$prog" | awk '{for(i=1;i<NF;i++) if($i=="send") print $(i+1)}' | sort -u); do
    "$bin/srv" "$s" >> "$out/srv.txt" 2>&1 &
    sp="$sp $!"
done
sleep 1
"$bin/budget" create hungry -w 10ms -b 500us || die "create hungry"
"$bin/budget" create shared -w 10ms -b 500us --demote-senders || die "create shared"
for p in $sp; do "$bin/budget" join shared -s "$p" || die "join $p"; done
rules_from_bound
start_loop "$secs"
sleep 1
"$bin/budget" run -g hungry -- "$bin/hog" "$prog" > "$out/hog.txt" 2>&1 &
hp=$!
sleep 1
hogpid=$(slay -p hog 2> /dev/null | head -1)
[ -n "$hogpid" ] || hogpid=$(pidin -F '%a %n' | awk '/bin\/hog/ {print $1; exit}')
# Word splitting is wanted: one pid per server.
# NOWATCH=1: no watcher. It runs at FIFO 62 and every procfs request it makes
# is served by a procnto thread at that priority, so it delays the loop it is
# there to explain; use it to see states, not to count misses.
if [ -z "${NOWATCH:-}" ]; then
    "$bin/p10_watch" $((secs - 2)) "$bd" $sp $hogpid > "$out/watch.txt" 2>&1 &
    wp=$!
else
    echo "T0 0" > "$out/watch.txt"
    wp=
fi
wait_loop
[ -n "$wp" ] && wait "$wp" 2> /dev/null
end_proc $(slay -p hog 2> /dev/null)
wait "$hp" 2> /dev/null
end_proc $sp
stop_budgetd
verdict_line=$(set -- $(loop_stats); echo "$1 releases, $2 misses, longest start delay $3 ns (rule $rule_b ns)")
echo "diag: $verdict_line" | tee "$out/verdict.txt"
