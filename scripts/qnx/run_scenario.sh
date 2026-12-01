#!/bin/sh
# run_scenario.sh - runs one scenario of design section 14 on the QNX guest.
#
#   sh /tmp/budgetd/scripts/run_scenario.sh S0|S1|S2|S2T|S4|...|S9|S11
#
# Expects the binaries in /tmp/budgetd/bin (docs/windows-runbook.md) and
# writes everything into /tmp/evidence/<scenario>/:
#   loop.csv     one row per loop job (design 7.6)
#   loop.txt     the loop's own summary line
#   canary.csv   the guest's own timing noise, one row per 10 ms (canary.c)
#   events.log   /dev/budget/events for the whole run
#   bound.txt    `budget bound` for this run's groups and J0: where the rule comes from
#   *.hog        the attack program that ran
#   verdict.txt  releases, misses, longest delay, the rule, and the canary's worst
#
# The loop runs at FIFO 20 on CPU 1 (T 10ms, e 1ms), the hog at FIFO 30 on
# CPU 1, the canary at FIFO 63 on CPU 1 and budgetd at FIFO 60 on CPU 0
# (design 5.3). A hog lives at most 60 s, so long runs start it again under
# `budget run` once a minute.
#
# S0 measures J0 and must run first on every boot; every other scenario
# computes its rule from it (lib.sh). S2T is S2 under `budgetd -m timer`,
# judged against the rule first registered for that mechanism (design 5.3.1).
#
# Shorter runs for development: S0_SECS and S2_SECS (default 600 each).
#
# S10 (red team) has its own script: redteam_judge.sh.

. "${0%/*}/lib.sh"
sc=${1:-}

usage() {
    echo "usage: sh run_scenario.sh S0|S1|S2|S2T|S4|S5|S6|S7|S8|S9|S11" >&2
    exit 2
}

new_out() {
    out=$ev_root/$1
    rm -rf "$out"
    # A 10-minute scenario writes about 40 MB before it is packed; the
    # others a few.
    need_space 15000
    mkdir -p "$out" || die "cannot make $out"
    { uname -a; date; echo "budgetd options: ${bd_opts:-(none)}"; } > "$out/run.txt"
}

budget() {
    "$bin/budget" "$@" || die "budget $* failed"
}

# hog_chain GROUP RUNS FILE: RUNS hogs of 60 s, one after another.
hog_chain() {
    i=0
    while [ "$i" -lt "$2" ]; do
        "$bin/budget" run -g "$1" -- "$bin/hog" "$3" >> "$out/hog.txt" 2>&1
        i=$((i + 1))
    done
}

# verdict NAME RULE_NS|-: judge loop.csv. "-" means reported, no pass rule.
verdict() {
    [ -s "$out/loop.csv" ] || die "no $out/loop.csv (see $out/loop.txt)"
    set -- "$1" "$2" $(loop_stats) $(canary_stats)
    noise="canary: $6 wakes, latest $7 ns, $8 ticks slept through"
    if [ "$2" = - ]; then
        line="$1: $3 releases, $4 misses, longest start delay $5 ns (reported, no pass rule); $noise"
    elif [ "$4" -eq 0 ] && [ "$5" -le "$2" ]; then
        line="$1: $3 releases, $4 misses, longest start delay $5 ns (rule $2 ns): PASS; $noise"
    else
        line="$1: $3 releases, $4 misses, longest start delay $5 ns (rule $2 ns): FAIL; $noise"
    fi
    echo "$line${j0_note:-}" | tee "$out/verdict.txt"
}

# hog programs (design 10). Each repeats forever, so the 60 s kill ends it.
write_hog() {
    case $1 in
    hog8) printf '%s\n' '# 8 threads at the hog priority, always running' \
        'spawn 8 inherit { repeat forever { spin 10ms } }' ;;
    hog1) printf '%s\n' '# one thread, always running' 'repeat forever { spin 10ms }' ;;
    spawn50) printf '%s\n' '# S4: 50 threads that raise themselves back to 40 whenever they find' \
        '# themselves lowered, so every window the rescan has escapes to catch.' \
        '# (50 threads made once at priority 40 are lowered and restored by the' \
        '# normal window cycle and never escape: that was the first S4.)' \
        'spawn 50 prio 40 { repeat forever { spin 1ms; setprio 40 } }' ;;
    fork10) printf '%s\n' '# S5: 10 child processes' \
        'fork 10 { repeat forever { spin 10ms } }' ;;
    edge) printf '%s\n' '# S6: 2 ms bursts on the hog'"'"'s own 10 ms grid, so they straddle windows' \
        'spawn 4 inherit { edge 2ms 8ms 6000 }' ;;
    send) printf '%s\n' '# S11: the work runs on srv, not on the hog' \
        'spawn 2 inherit { send budsrv forever 2ms }' ;;
    esac > "$out/$1.hog"
}

# Group "hungry" (design 5.3): 2 ms of CPU every 10 ms, bg priority 5.
budgeted() {
    # $1 seconds, $2 hog program, $3 rule: B, ESCAPE or -; rest: extra create options
    secs=$1
    prog=$2
    kind=$3
    shift 3
    write_hog "$prog"
    start_budgetd
    budget create hungry -w 10ms -b 2ms "$@"
    rules_from_bound
    start_loop "$secs"
    sleep 1
    hog_chain hungry $(((secs + 59) / 60)) "$out/$prog.hog" &
    ch=$!
    sleep 5
    "$bin/budget" show -l > "$out/show.txt" 2>&1
    wait_loop
    cat /dev/budget/hungry > "$out/group_end.txt" 2>&1
    end_proc $(slay -p hog 2> /dev/null)
    wait "$ch" 2> /dev/null
    budget delete hungry
    stop_budgetd
    case $kind in
    B) verdict "$sc" "$rule_b" ;;
    ESCAPE) verdict "$sc" "$rule_escape" ;;
    *) verdict "$sc" - ;;
    esac
}

# S11: two groups are charged (the hog's and the server's), 0.5 ms each
# (design 5.3), and the rule is B for those groups: J0 + 8 ms.
s11_arm() {
    # $1 arm a|b|c
    new_out "S11$1"
    write_hog send
    start_budgetd
    "$bin/srv" budsrv > "$out/srv.txt" 2>&1 &
    sp=$!
    sleep 1
    budget create hungry -w 10ms -b 500us
    case $1 in
    b)
        budget create shared -w 10ms -b 500us
        budget join shared -s "$sp"
        ;;
    c)
        budget create shared -w 10ms -b 500us --demote-senders
        budget join shared -s "$sp"
        ;;
    esac
    rules_from_bound
    start_loop 120
    sleep 1
    hog_chain hungry 2 "$out/send.hog" &
    ch=$!
    sleep 5
    "$bin/budget" show -l > "$out/show.txt" 2>&1
    pidin > "$out/pidin_mid.txt" 2>&1
    wait_loop
    end_proc $(slay -p hog 2> /dev/null)
    wait "$ch" 2> /dev/null
    end_proc "$sp"
    stop_budgetd
    case $1 in
    c) verdict "S11c" "$rule_b" ;;
    *) verdict "S11$1 (expected to fail)" "$rule_b" ;;
    esac
}

[ -x "$bin/budgetd" ] || die "no $bin/budgetd; copy build/qnx there first"

case $sc in
S0)
    new_out S0
    start_loop "${S0_SECS:-600}"
    wait_loop
    verdict "S0 (J0 is the longest start delay)" -
    set -- $(loop_stats)
    echo "$3" > "$out/j0_ns"
    ;;
S1)
    new_out S1
    j0_load
    write_hog hog8
    start_loop 30
    sleep 1
    "$bin/hog" "$out/hog8.hog" > "$out/hog.txt" 2>&1 &
    hp=$!
    wait_loop
    end_proc "$hp"
    # No budgetd here, so no `budget bound`: the single-group rule J0 + 7 ms.
    verdict "S1 (expected to fail)" $((j0_ns + 7000000))
    ;;
S2)
    new_out S2
    j0_load
    CANARY0=1
    budgeted "${S2_SECS:-600}" hog8 B
    CANARY0=
    ;;
S2T)
    # The mechanism of the first registration, against its own rule: a kernel
    # CPU-time timer and B = J0 + 7 ms. `budget bound` would say J0 + 9 ms for
    # this mode now; that number goes to bound.txt, the verdict uses the old one.
    new_out S2T
    j0_load
    bd_opts="$bd_opts -m timer"
    write_hog hog8
    start_budgetd
    budget create hungry -w 10ms -b 2ms
    rules_from_bound
    start_loop 120
    sleep 1
    hog_chain hungry 2 "$out/hog8.hog" &
    ch=$!
    sleep 5
    "$bin/budget" show -l > "$out/show.txt" 2>&1
    wait_loop
    cat /dev/budget/hungry > "$out/group_end.txt" 2>&1
    end_proc $(slay -p hog 2> /dev/null)
    wait "$ch" 2> /dev/null
    budget delete hungry
    stop_budgetd
    verdict "S2T (kernel timer, judged by the first registration's B = J0 + 7 ms)" $((j0_ns + 7000000))
    ;;
S3)
    die "S3 (kernel sporadic scheduling) was retired on 2026-11-30: see probe D6 in docs/day1-probes.md"
    ;;
S4)
    new_out S4
    j0_load
    budgeted 60 spawn50 ESCAPE
    ;;
S5)
    new_out S5
    j0_load
    budgeted 60 fork10 ESCAPE
    ;;
S6)
    new_out S6
    j0_load
    budgeted 60 edge B
    ;;
S7)
    # budgetd -m timer, and the hog takes its own CPU-time timer first, so
    # budgetd's timer_create fails and that member is polled. The rule is B
    # for timer mode (two ticks per window): J0 + 9 ms.
    new_out S7
    j0_load
    bd_opts="$bd_opts -m timer"
    write_hog hog8
    start_budgetd
    budget create hungry -w 10ms -b 2ms
    rules_from_bound
    "$bin/hog" -t "$out/hog8.hog" > "$out/hog.txt" 2>&1 &
    hp=$!
    sleep 1
    budget join hungry "$hp"
    start_loop 50
    wait_loop
    "$bin/budget" show -l > "$out/show.txt" 2>&1
    end_proc "$hp"
    budget delete hungry
    stop_budgetd
    verdict S7 "$rule_b"
    ;;
S8)
    # kill -9 budgetd while the hog is lowered, restart it on the same
    # journal, and look at every hog thread's priority after each step.
    # The window here is 1 s with a 100 ms budget, not the demo's 10 ms, so
    # that the group stays lowered for 0.9 s at a time and the kill can be
    # sent only after the group file says state=demoted. No loop runs: this
    # scenario is about the journal, and its pass rule is
    #   threads at priority 5 after the kill      > 0  (they were left low)
    #   `replay restored=` in the event log       > 0  (the journal put them back)
    #   threads at priority 5 after the restart   = 0
    new_out S8
    write_hog hog8
    start_budgetd
    budget create hungry -w 1s -b 100ms
    hog_chain hungry 1 "$out/hog8.hog" &
    ch=$!
    sleep 3
    n=0
    until grep -q '^state=demoted' /dev/budget/hungry 2> /dev/null; do
        n=$((n + 1))
        [ "$n" -gt 5000 ] && die "S8: the group never reported state=demoted"
    done
    kill -9 "$bd"
    pidin > "$out/pidin_after_kill.txt" 2>&1
    wait "$bd" 2> /dev/null
    kill "$ev" 2> /dev/null
    wait "$ev" 2> /dev/null
    echo "budgetd killed with SIGKILL" >> "$out/events.log"
    low_kill=$(awk '$3 ~ /bin\/hog$/ && $4 == "5f"' "$out/pidin_after_kill.txt" | wc -l)
    sleep 2
    start_budgetd keep
    sleep 1
    pidin > "$out/pidin_after_restart.txt" 2>&1
    low_restart=$(awk '$3 ~ /bin\/hog$/ && $4 == "5f"' "$out/pidin_after_restart.txt" | wc -l)
    restored=$(grep "event=replay" "$out/events.log" | tail -1 | sed "s/.*restored=//; s/ .*//")
    end_proc $(slay -p hog 2> /dev/null)
    wait "$ch" 2> /dev/null
    stop_budgetd
    low_kill=$(echo $low_kill)
    low_restart=$(echo $low_restart)
    restored=${restored:-0}
    if [ "$low_kill" -gt 0 ] && [ "$restored" -gt 0 ] && [ "$low_restart" -eq 0 ]; then
        word=PASS
    else
        word=FAIL
    fi
    echo "S8: hog threads at priority 5 after the kill $low_kill, journal replay restored $restored, at priority 5 after the restart $low_restart: $word" |
        tee "$out/verdict.txt"
    ;;
S9)
    # budgetd's own CPU use with 1, 4 and 16 groups, one single-thread hog
    # each. 2 ms in 100 ms per group: L = 3.5 ms, so 16 groups are 56% of a CPU
    # and pass the admission check next to the loop.
    j0_load
    for ng in 1 4 16; do
        new_out "S9/$ng"
        write_hog hog1
        start_budgetd
        k=1
        chs=
        while [ "$k" -le "$ng" ]; do
            budget create "g$k" -w 100ms -b 2ms
            hog_chain "g$k" 1 "$out/hog1.hog" &
            chs="$chs $!"
            k=$((k + 1))
        done
        start_loop 60
        sleep 5
        pidin -p "$bd" times > "$out/budgetd_times_start.txt" 2>&1
        sleep 50
        pidin -p "$bd" times > "$out/budgetd_times_end.txt" 2>&1
        wait_loop
        end_proc $(slay -p hog 2> /dev/null)
        # Word splitting is wanted: one pid per chain.
        wait $chs 2> /dev/null
        stop_budgetd
        verdict "S9 with $ng groups" -
    done
    ;;
S10)
    die "S10 is the red team: sh /tmp/budgetd/scripts/redteam_judge.sh QUEUE_DIR"
    ;;
S11)
    j0_load
    s11_arm a
    s11_arm b
    s11_arm c
    ;;
*)
    usage
    ;;
esac
