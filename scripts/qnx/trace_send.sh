#!/bin/sh
# trace_send.sh - one attack program under the S11 (c) setup, with the kernel
# event trace running in ring mode and stopped by the loop the moment one of
# its releases is late (probes/p12_traceloop.c). Decode the result on the host
# with `traceprinter -f` (scripts/host/trace_decode.py).
#
#   sh /tmp/budgetd/scripts/trace_send.sh PROGRAM.hog [SECONDS] [LATE_US]
#
# Writes /tmp/evidence/trace/: trace.kev, pidin.txt (processes and threads at
# the stop), loop.txt (the loop's line with the late release), prog.hog,
# budgetd.log, events.log. Exit status 0 when the loop finished without a
# late release (no trace is kept in that case).
#
# Environment: TRACE_K (kernel buffers per CPU, default 256), NOBUDGETD=1 (run
# the attack without budgetd, to see the unprotected case).

. "${0%/*}/lib.sh"
prog=${1:?usage: trace_send.sh PROGRAM.hog [SECONDS] [LATE_US]}
secs=${2:-20}
late_us=${3:-3000}
out=$ev_root/trace
rm -rf "$out"
mkdir -p "$out" || die "cannot make $out"
cp "$prog" "$out/prog.hog"
slay -f tracelogger > /dev/null 2>&1
rm -f /dev/shmem/trace.kev
if [ -z "${NOBUDGETD:-}" ]; then
    start_budgetd
fi
sp=
for s in $(grep -v '^[[:space:]]*#' "$prog" | awk '{for(i=1;i<NF;i++) if($i=="send") print $(i+1)}' | sort -u); do
    "$bin/srv" "$s" >> "$out/srv.txt" 2>&1 &
    sp="$sp $!"
done
sleep 1
if [ -z "${NOBUDGETD:-}" ]; then
    "$bin/budget" create hungry -w 10ms -b 500us || die "create hungry"
    "$bin/budget" create shared -w 10ms -b 500us --demote-senders || die "create shared"
    for p in $sp; do "$bin/budget" join shared -s "$p" || die "join $p"; done
fi
(nohup tracelogger -r -w -k "${TRACE_K:-256}" -f /dev/shmem/trace.kev > "$out/tracelogger.txt" 2>&1 < /dev/null &)
sleep 2
"$bin/p12_traceloop" -s "$secs" -t "$late_us" > "$out/loop.txt" 2>&1 &
lp=$!
sleep 1
if [ -z "${NOBUDGETD:-}" ]; then
    "$bin/budget" run -g hungry -- "$bin/hog" "$prog" > "$out/hog.txt" 2>&1 &
else
    "$bin/hog" "$prog" > "$out/hog.txt" 2>&1 &
fi
hp=$!
wait "$lp"
rc=$?
pidin -F '%a %b %n %J %I %L %O %p' > "$out/pidin.txt" 2>&1
pidin >> "$out/pidin.txt" 2>&1
sleep 1
end_proc $(slay -p hog 2> /dev/null)
wait "$hp" 2> /dev/null
end_proc $sp
[ -z "${NOBUDGETD:-}" ] && stop_budgetd
if [ "$rc" -eq 3 ]; then
    sleep 1
    cp /dev/shmem/trace.kev "$out/trace.kev"
    echo "trace: late release, trace kept ($(wc -c < "$out/trace.kev") bytes); $(tail -1 "$out/loop.txt")"
else
    slay -f tracelogger > /dev/null 2>&1
    echo "trace: no late release; $(tail -1 "$out/loop.txt")"
fi
rm -f /dev/shmem/trace.kev
exit 0
