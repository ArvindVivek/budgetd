# lib.sh - shared by run_scenario.sh and redteam_judge.sh; sourced, not run.
#
# Everything a run needs to be judged the same way everywhere:
#   - J0 comes from scenario S0 on this boot (/tmp/evidence/S0/j0_ns);
#   - every pass rule is computed from that J0 by `budget bound` against the
#     groups that actually exist, never typed into a script (design 5.3);
#   - `canary` runs next to every loop, so each result carries the guest's
#     own timing noise for the same seconds (design 5.4).

bin=/tmp/budgetd/bin
ev_root=${BUDGETD_EVIDENCE:-/tmp/evidence}
# Extra budgetd options, e.g. BUDGETD_OPTS="-m timer".
bd_opts=${BUDGETD_OPTS:-}

die() {
    echo "${0##*/}: $*" >&2
    exit 1
}

# Whatever way a script ends, nothing it started may outlive it: a budgetd
# left behind would keep /dev/budget and serve the next scenario with old
# state (this happened on 2026-11-30).
cleanup() {
    [ -n "${ev:-}" ] && kill "$ev" 2> /dev/null
    hogs=$(slay -p hog 2> /dev/null)
    # Word splitting is wanted: one pid per word.
    [ -n "$hogs" ] && end_proc $hogs
    [ -n "${sp:-}" ] && end_proc $sp
    [ -n "${lp:-}" ] && kill "$lp" 2> /dev/null
    [ -n "${cn:-}" ] && kill "$cn" 2> /dev/null
    [ -n "${c0p:-}" ] && kill "$c0p" 2> /dev/null
    [ -n "${bd:-}" ] && kill -9 "$bd" 2> /dev/null
}
trap cleanup EXIT

# j0_load: sets j0_ns from S0, or from J0_NS when S0 has not run on this boot.
j0_load() {
    if [ -n "${J0_NS:-}" ]; then
        j0_ns=$J0_NS
    elif [ -s "$ev_root/S0/j0_ns" ]; then
        j0_ns=$(cat "$ev_root/S0/j0_ns")
    else
        die "no J0: run scenario S0 first (it writes $ev_root/S0/j0_ns), or set J0_NS"
    fi
    # budget takes whole microseconds; round J0 up.
    j0_us=$(((j0_ns + 999) / 1000))
}

# start_budgetd [keep]: a fresh budgetd unless "keep" (S8 restart), then the
# event capture. Waits up to 10 s for /dev/budget/ctl.
start_budgetd() {
    if [ "${1:-}" != keep ]; then
        rm -f /dev/shmem/budgetd.journal
    fi
    # No other budgetd may be serving /dev/budget.
    if [ -e /dev/budget/ctl ]; then
        slay -f -s KILL budgetd > /dev/null 2>&1
        sleep 1
        [ -e /dev/budget/ctl ] && die "another budgetd holds /dev/budget and will not die"
    fi
    # Word splitting of $bd_opts is wanted.
    "${BUDGETD_BIN:-$bin/budgetd}" $bd_opts >> "$out/budgetd.log" 2>&1 &
    bd=$!
    tries=0
    while [ ! -e /dev/budget/ctl ]; do
        tries=$((tries + 1))
        [ "$tries" -gt 10 ] && die "budgetd did not start (see $out/budgetd.log)"
        kill -0 "$bd" 2> /dev/null || die "budgetd exited at once (see $out/budgetd.log)"
        sleep 1
    done
    cat /dev/budget/events >> "$out/events.log" 2> /dev/null &
    ev=$!
}

stop_budgetd() {
    kill "$ev" 2> /dev/null
    kill "$bd" 2> /dev/null
    wait "$bd" 2> /dev/null
    wait "$ev" 2> /dev/null
    bd=
    ev=
    rm -f /dev/shmem/budgetd.journal
}

# rules_from_bound: with every group of the run created, ask budgetd's own
# calculator for the rules. Sets rule_b and rule_escape (ns) and keeps the
# full text in bound.txt.
rules_from_bound() {
    # budget bound exits 1 when the response bound is above T; the numbers
    # are printed all the same and the run is still judged by B.
    "$bin/budget" bound --loop "10ms,1ms,${j0_us}us" > "$out/bound.txt" 2>&1
    rule_b=$(awk '/^wakeup bound B =/ {printf "%d", $5 * 1000000}' "$out/bound.txt")
    esc=$(awk '/^escape allowance/ {printf "%d", $(NF-1) * 1000000}' "$out/bound.txt")
    [ -n "$rule_b" ] && [ -n "$esc" ] || die "cannot read the bound (see $out/bound.txt)"
    rule_escape=$((rule_b + esc))
    # The registration (design 5.3) promises no deadline miss only while the
    # response bound is T or less, which needs a small enough J0. Say so in
    # the verdict when this boot's J0 is too large for that.
    j0_note=
    if grep -q 'MISSES the deadline' "$out/bound.txt"; then
        j0_note="; NOTE: with J0 = $j0_ns ns the response bound is above T, so the no-miss claim does not cover this boot"
    fi
    echo "J0 = $j0_ns ns (used as ${j0_us} us), B = $rule_b ns, escape rule = $rule_escape ns" \
        >> "$out/bound.txt"
}

# start_loop SECONDS: the protected loop and, for the same seconds plus a
# margin, the canary on the same CPU.
start_loop() {
    "$bin/canary" -s $(($1 + 2)) -o "$out/canary.csv" > "$out/canary.txt" 2>&1 &
    cn=$!
    # CANARY0=1: a second canary on budgetd's CPU, 1 ms buckets, priority 61 (above
    # budgetd's 60, below nothing it must not delay). A poll of budgetd that comes
    # late because that CPU was stopped shows there too (design 5.3.2); only S2 asks.
    c0p=
    if [ -n "${CANARY0:-}" ]; then
        "$bin/canary" -p 61 -c 0 -b 1 -s $(($1 + 2)) -o "$out/canary0.csv" > "$out/canary0.txt" 2>&1 &
        c0p=$!
    fi
    "$bin/loop" -s "$1" -o "$out/loop.csv" > "$out/loop.txt" 2>&1 &
    lp=$!
}

wait_loop() {
    wait "$lp"
    wait "$cn"
    [ -n "${c0p:-}" ] && wait "$c0p"
}

# end_proc PID...: SIGKILL, and make sure it lands. On QNX 8.0 the signal is
# not acted on while the process's first thread is READY behind a spinning
# FIFO thread of its own priority (probe D5), so that thread is lifted above
# its siblings for the moment it needs to die.
end_proc() {
    for p in "$@"; do
        kill -9 "$p" 2> /dev/null || continue
        slay -f -Q -T 1 -P 62 "$p" > /dev/null 2>&1
        wait "$p" 2> /dev/null
    done
}

# loop_stats: "releases misses max_delay_ns" from loop.csv.
loop_stats() {
    awk -F, 'NR>1{n++; if($7>0)m++; if($5>d)d=$5} END{print n+0, m+0, d+0}' "$out/loop.csv"
}

# canary_stats: "wakes max_late_ns skipped_ticks" from canary.csv.
canary_stats() {
    awk -F, 'NR>1{n+=$2; s+=$4; if($3>d)d=$3} END{print n+0, d+0, s+0}' "$out/canary.csv"
}

# pack_tree and need_space (the guest disk is small): pack.sh
. "${0%/*}/pack.sh"
