#!/bin/sh
# demo.sh - the two flows shown in the video, as one script each, so that a
# terminal recording of them shows exactly what ran (video/clips/).
#
#   sh /tmp/budgetd/scripts/demo.sh cap      the loop alone, next to a hog, and next to a capped hog
#   sh /tmp/budgetd/scripts/demo.sh flood    the IPC flood: server capped, then senders lowered too
#
# Every command is printed before it runs. These are short runs for the
# camera (5 to 10 s each); the numbers that count come from run_scenario.sh.
# Run scenario S0 first on this boot, or set J0_NS: the bound needs J0.

. "${0%/*}/lib.sh"
out=/tmp/demo.$$
mkdir -p "$out" || die "cannot make $out"
PATH=$bin:$PATH
j0_load

say() {
    echo
    echo "# $*"
}

show() {
    echo "\$ $*"
    "$@"
}

hog8() {
    printf '%s\n' 'spawn 8 inherit { repeat forever { spin 10ms } }' > "$out/hog8.hog"
}

case ${1:-} in
cap)
    hog8
    say "A control loop: one job every 10 ms at priority 20, 1 ms of work each."
    show loop -s 5
    say "A neighbour arrives: 8 busy threads at priority 30. No budgetd yet."
    echo "\$ hog hog8.hog &"
    hog "$out/hog8.hog" > /dev/null 2>&1 &
    hp=$!
    show loop -s 5
    end_proc "$hp"
    say "Start budgetd and give the neighbour 2 ms of CPU every 10 ms."
    echo "\$ budgetd &"
    start_budgetd
    show budget create hungry -w 10ms -b 2ms
    echo "\$ budget run -g hungry -- hog hog8.hog &"
    budget run -g hungry -- hog "$out/hog8.hog" > /dev/null 2>&1 &
    rp=$!
    sleep 1
    show loop -s 10
    say "What budgetd did, and the bound it promises for this loop (J0 = ${j0_us} us on this boot)."
    show cat /dev/budget/hungry
    echo "\$ budget bound --loop 10ms,1ms,${j0_us}us"
    budget bound --loop "10ms,1ms,${j0_us}us"
    end_proc $(slay -p hog 2> /dev/null)
    wait "$rp" 2> /dev/null
    stop_budgetd
    ;;
flood)
    printf '%s\n' 'thread { send budsrv forever 2ms }' 'send budsrv forever 2ms' > "$out/flood.hog"
    say "The attack: the neighbour does no work itself. Two threads ask a shared server to do it."
    show cat "$out/flood.hog"
    for arm in b c; do
        opt=
        if [ "$arm" = c ]; then
            opt=--demote-senders
            say "Same attack. This time budgetd also lowers the threads that send to the server."
        else
            say "Cap the neighbour and cap the server. The next message lifts the server again."
        fi
        echo "\$ budgetd &; srv budsrv &"
        start_budgetd
        srv budsrv > /dev/null 2>&1 &
        sp=$!
        sleep 1
        show budget create hungry -w 10ms -b 0.5ms
        # Word splitting of $opt is wanted.
        show budget create shared -w 10ms -b 0.5ms $opt
        show budget join shared -s "$sp"
        echo "\$ budget run -g hungry -- hog flood.hog &"
        budget run -g hungry -- hog "$out/flood.hog" > /dev/null 2>&1 &
        rp=$!
        sleep 1
        show loop -s 10
        end_proc $(slay -p hog 2> /dev/null)
        wait "$rp" 2> /dev/null
        end_proc "$sp"
        stop_budgetd
    done
    ;;
*)
    echo "usage: sh demo.sh cap|flood" >&2
    exit 2
    ;;
esac
rm -rf "$out"
