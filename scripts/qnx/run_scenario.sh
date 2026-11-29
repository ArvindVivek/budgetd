#!/bin/sh
# run_scenario.sh - runs one scenario of design section 14 on the QNX VM.
#
#   sh /tmp/budgetd/scripts/run_scenario.sh S0|S1|...|S11
#
# Expects the binaries in /tmp/budgetd/bin (docs/windows-runbook.md step 6)
# and writes everything into /tmp/evidence/<scenario>/:
#   loop.csv     one row per loop job (design 7.6)
#   loop.txt     the loop's own summary line
#   events.log   /dev/budget/events for the whole run
#   *.hog        the attack program that ran
#   verdict.txt  releases, misses, longest delay and the pass rule
#
# The loop runs at FIFO 20 on CPU 1 (T 10ms, e 1ms), the hog at FIFO 30 on
# CPU 1 and budgetd at FIFO 60 on CPU 0 (design 5.3). A hog lives at most
# 60 s, so long runs start it again under `budget run` once a minute; every
# hog program here repeats forever, so each run lasts the full 60 s and the
# chain ends with the loop.
#
# S10 (red team) has its own script: redteam_judge.sh.

bin=/tmp/budgetd/bin
sc=${1:-}

# Pass rules in ns (design 5.3): B, the escape rule B + S + R_cap, and the
# poll-mode rule.
RULE_B=7200000
RULE_ESCAPE=12700000
RULE_POLL=9200000

usage() {
    echo "usage: sh run_scenario.sh S0|S1|S2|S3|S4|S5|S6|S7|S8|S9|S11" >&2
    exit 2
}

die() {
    echo "run_scenario: $*" >&2
    exit 1
}

new_out() {
    out=/tmp/evidence/$1
    mkdir -p "$out" || die "cannot make $out"
}

# start_budgetd [keep]: a fresh budgetd unless "keep" (S8 restart), then the
# event capture. Waits up to 10 s for /dev/budget/ctl.
start_budgetd() {
    if [ "${1:-}" != keep ]; then
        rm -f /dev/shmem/budgetd.journal
    fi
    "$bin/budgetd" >> "$out/budgetd.log" 2>&1 &
    bd=$!
    n=0
    while [ ! -e /dev/budget/ctl ]; do
        n=$((n + 1))
        [ "$n" -gt 10 ] && die "budgetd did not start (see $out/budgetd.log)"
        sleep 1
    done
    cat /dev/budget/events >> "$out/events.log" &
    ev=$!
}

stop_budgetd() {
    kill "$ev" 2> /dev/null
    kill "$bd" 2> /dev/null
    wait "$bd" 2> /dev/null
    wait "$ev" 2> /dev/null
    rm -f /dev/shmem/budgetd.journal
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

# start_loop SECONDS: the protected loop, in the background.
start_loop() {
    "$bin/loop" -s "$1" -o "$out/loop.csv" > "$out/loop.txt" 2>&1 &
    lp=$!
}

# verdict NAME RULE_NS|-: judge loop.csv. "-" means reported, no pass rule.
verdict() {
    [ -s "$out/loop.csv" ] || die "no $out/loop.csv (see $out/loop.txt)"
    set -- "$1" "$2" $(awk -F, 'NR>1{n++; if($7>0)m++; if($5>d)d=$5} END{print n+0, m+0, d+0}' "$out/loop.csv")
    if [ "$2" = - ]; then
        line="$1: $3 releases, $4 misses, longest start delay $5 ns (reported, no pass rule)"
    elif [ "$4" -eq 0 ] && [ "$5" -le "$2" ]; then
        line="$1: $3 releases, $4 misses, longest start delay $5 ns (rule $2 ns): PASS"
    else
        line="$1: $3 releases, $4 misses, longest start delay $5 ns (rule $2 ns): FAIL"
    fi
    echo "$line" | tee "$out/verdict.txt"
}

# hog programs (design 10). Each repeats forever, so the 60 s kill ends it.
write_hog() {
    case $1 in
    hog8) printf '%s\n' '# 8 threads at the hog priority, always running' \
        'spawn 8 inherit { repeat forever { spin 10ms } }' ;;
    hog1) printf '%s\n' '# one thread, always running' 'repeat forever { spin 10ms }' ;;
    spawn50) printf '%s\n' '# S4: 50 new threads above the loop (escape attempt)' \
        'spawn 50 prio 40 { repeat forever { spin 10ms } }' ;;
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
    # $1 seconds, $2 hog program, $3 rule, rest: extra create options
    secs=$1
    prog=$2
    rule=$3
    shift 3
    write_hog "$prog"
    start_budgetd
    budget create hungry -w 10ms -b 2ms "$@"
    start_loop "$secs"
    sleep 1
    hog_chain hungry $(((secs + 59) / 60)) "$out/$prog.hog" &
    ch=$!
    sleep 5
    "$bin/budget" show -l > "$out/show.txt" 2>&1
    wait "$lp"
    wait "$ch"
    budget delete hungry
    stop_budgetd
    verdict "$sc" "$rule"
}

s11_arm() {
    # $1 arm a|b|c
    new_out "S11$1"
    write_hog send
    start_budgetd
    "$bin/srv" budsrv > "$out/srv.txt" 2>&1 &
    sp=$!
    sleep 1
    budget create hungry -w 10ms -b 2ms
    case $1 in
    b)
        budget create shared -w 10ms -b 2ms
        budget join shared -s "$sp"
        ;;
    c)
        budget create shared -w 10ms -b 2ms --demote-senders
        budget join shared -s "$sp"
        ;;
    esac
    start_loop 120
    sleep 1
    hog_chain hungry 2 "$out/send.hog" &
    ch=$!
    sleep 5
    "$bin/budget" show -l > "$out/show.txt" 2>&1
    wait "$lp"
    wait "$ch"
    kill "$sp" 2> /dev/null
    wait "$sp" 2> /dev/null
    stop_budgetd
    case $1 in
    c) verdict "S11c" "$RULE_B" ;;
    *) verdict "S11$1 (expected to fail)" "$RULE_B" ;;
    esac
}

[ -x "$bin/budgetd" ] || die "no $bin/budgetd; copy build/qnx there first"

case $sc in
S0)
    new_out S0
    start_loop 600
    wait "$lp"
    verdict "S0 (J0 is the longest start delay)" -
    ;;
S1)
    new_out S1
    write_hog hog8
    start_loop 30
    sleep 1
    "$bin/hog" "$out/hog8.hog" > "$out/hog.txt" 2>&1 &
    hp=$!
    wait "$lp"
    kill "$hp" 2> /dev/null
    wait "$hp" 2> /dev/null
    verdict "S1 (expected to fail)" "$RULE_B"
    ;;
S2)
    new_out S2
    budgeted 600 hog8 "$RULE_B"
    ;;
S3)
    new_out S3
    budgeted 120 hog8 - --sporadic
    ;;
S4)
    new_out S4
    budgeted 60 spawn50 "$RULE_ESCAPE"
    ;;
S5)
    new_out S5
    budgeted 60 fork10 "$RULE_ESCAPE"
    ;;
S6)
    new_out S6
    budgeted 60 edge "$RULE_B"
    ;;
S7)
    # The hog takes its own CPU-time timer first, so budgetd's timer_create
    # fails and the group runs in poll mode.
    new_out S7
    write_hog hog8
    start_budgetd
    budget create hungry -w 10ms -b 2ms
    "$bin/hog" -t "$out/hog8.hog" > "$out/hog.txt" 2>&1 &
    hp=$!
    sleep 1
    budget join hungry "$hp"
    start_loop 50
    wait "$lp"
    "$bin/budget" show -l > "$out/show.txt" 2>&1
    wait "$hp"
    budget delete hungry
    stop_budgetd
    verdict S7 "$RULE_POLL"
    ;;
S8)
    # kill -9 while the hog is demoted, restart on the same journal, and
    # record every thread's priority right after.
    new_out S8
    write_hog hog8
    start_budgetd
    budget create hungry -w 10ms -b 2ms
    start_loop 60
    sleep 1
    hog_chain hungry 1 "$out/hog8.hog" &
    ch=$!
    sleep 20
    pidin > "$out/pidin_before_kill.txt" 2>&1
    kill -9 "$bd"
    wait "$bd" 2> /dev/null
    kill "$ev" 2> /dev/null
    echo "budgetd killed with SIGKILL" >> "$out/events.log"
    sleep 2
    start_budgetd keep
    sleep 1
    pidin > "$out/pidin_after_restart.txt" 2>&1
    wait "$lp"
    wait "$ch"
    stop_budgetd
    verdict "S8 (check pidin_after_restart.txt for threads still at priority 5)" -
    ;;
S9)
    # budgetd's own CPU use with 1, 4 and 16 groups, one single-thread hog
    # each. 5% per group keeps 16 groups under the admission limit.
    for n in 1 4 16; do
        new_out "S9/$n"
        write_hog hog1
        start_budgetd
        k=1
        chs=
        while [ "$k" -le "$n" ]; do
            budget create "g$k" -w 100ms -b 5ms
            hog_chain "g$k" 1 "$out/hog1.hog" &
            chs="$chs $!"
            k=$((k + 1))
        done
        start_loop 60
        sleep 5
        pidin -p "$bd" times > "$out/budgetd_times_start.txt" 2>&1
        sleep 50
        pidin -p "$bd" times > "$out/budgetd_times_end.txt" 2>&1
        wait "$lp"
        # Word splitting is wanted: one pid per chain.
        wait $chs
        stop_budgetd
        verdict "S9 with $n groups" -
    done
    ;;
S10)
    die "S10 is the red team: sh /tmp/budgetd/scripts/redteam_judge.sh QUEUE_DIR"
    ;;
S11)
    s11_arm a
    s11_arm b
    s11_arm c
    ;;
*)
    usage
    ;;
esac
