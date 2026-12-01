#!/bin/sh
# demo.sh - the flows shown in the video, one mode each, so that a terminal
# recording of a mode shows exactly what ran (video/clips/).
#
#   sh /tmp/budgetd/scripts/demo.sh hog       the loop alone, then next to an uncapped hog
#   sh /tmp/budgetd/scripts/demo.sh cap       the same hog under a 2 ms in 10 ms budget
#   sh /tmp/budgetd/scripts/demo.sh restore   kill -9 budgetd while the hog is lowered, restart it
#   sh /tmp/budgetd/scripts/demo.sh flood     the IPC flood: server capped, then senders lowered too
#   sh /tmp/budgetd/scripts/demo.sh status    what budgetd reports about a capped group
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

# hog_prios: how many hog threads sit at each priority.
hog_prios() {
    echo "\$ pidin | grep bin/hog | (count by priority)"
    pidin | awk '$3 ~ /bin\/hog$/ {n[$4]++} END {for (p in n) print n[p] " threads at priority " p}'
}

case ${1:-} in
hog)
    hog8
    say "A control loop: one job every 10 ms at priority 20, 1 ms of work each."
    show loop -s 5
    say "A neighbour arrives: 8 busy threads at priority 30. Nothing limits them."
    echo "\$ hog hog8.hog &"
    hog "$out/hog8.hog" > /dev/null 2>&1 &
    hp=$!
    sleep 1
    # The loop cannot finish while the neighbour holds the CPU, so it runs
    # in the background and the neighbour is stopped after 4 s.
    echo "\$ loop -s 5"
    loop -s 5 &
    lp=$!
    sleep 4
    say "The loop could not run while the neighbour held the processor. Stop the neighbour."
    end_proc "$hp"
    wait "$lp" 2> /dev/null
    ;;
cap)
    hog8
    say "The same neighbour, 8 busy threads at priority 30. Start budgetd and give it 2 ms of CPU every 10 ms."
    echo "\$ budgetd &"
    start_budgetd
    show budget create hungry -w 10ms -b 2ms
    echo "\$ budget run -g hungry -- hog hog8.hog &"
    budget run -g hungry -- hog "$out/hog8.hog" > /dev/null 2>&1 &
    rp=$!
    sleep 1
    say "The loop again, next to the capped neighbour."
    show loop -s 10
    say "What budgetd did, and the bound it promises for this loop (J0 = ${j0_us} us on this boot)."
    show cat /dev/budget/hungry
    echo "\$ budget bound --loop 10ms,1ms,${j0_us}us"
    budget bound --loop "10ms,1ms,${j0_us}us"
    end_proc $(slay -p hog 2> /dev/null)
    wait "$rp" 2> /dev/null
    stop_budgetd
    ;;
restore)
    hog8
    say "budgetd lowers a program that used its budget. What if budgetd itself dies at that moment?"
    echo "\$ budgetd &"
    start_budgetd
    show budget create hungry -w 1s -b 100ms
    echo "\$ budget run -g hungry -- hog hog8.hog &"
    budget run -g hungry -- hog "$out/hog8.hog" > /dev/null 2>&1 &
    rp=$!
    sleep 3
    n=0
    until grep -q '^state=demoted' /dev/budget/hungry 2> /dev/null; do
        n=$((n + 1))
        [ "$n" -gt 5000 ] && die "the group never reported state=demoted"
    done
    say "The group is spent, so every thread of the program is at the background priority 5."
    hog_prios
    say "Now kill budgetd with SIGKILL."
    echo "\$ kill -9 budgetd"
    kill -9 "$bd"
    wait "$bd" 2> /dev/null
    kill "$ev" 2> /dev/null
    wait "$ev" 2> /dev/null
    say "Nobody is left to put the threads back. They stay lowered:"
    hog_prios
    say "Start budgetd again. It reads the journal it keeps in /dev/shmem."
    echo "\$ budgetd &"
    start_budgetd keep
    sleep 1
    say "The journal replay put every thread back to its saved priority:"
    show grep event=replay "$out/events.log"
    hog_prios
    say "The priorities are back, but the group itself is not recreated: until someone creates it again, the program runs uncapped."
    show ls /dev/budget
    end_proc $(slay -p hog 2> /dev/null)
    wait "$rp" 2> /dev/null
    stop_budgetd
    ;;
status)
    hog8
    echo "\$ budgetd &"
    start_budgetd
    show budget create hungry -w 10ms -b 2ms
    echo "\$ budget run -g hungry -- hog hog8.hog &"
    budget run -g hungry -- hog "$out/hog8.hog" > /dev/null 2>&1 &
    rp=$!
    sleep 3
    say "The group, as budgetd reports it."
    show cat /dev/budget/hungry
    say "Every group at a glance."
    show budget show -l
    say "The last events: a window ends, the budget is spent, threads are lowered."
    echo "\$ tail -n 6 events"
    tail -n 6 "$out/events.log"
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
        show budget create hungry -w 10ms -b 500us
        # Word splitting of $opt is wanted.
        show budget create shared -w 10ms -b 500us $opt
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
    echo "usage: sh demo.sh hog|cap|restore|status|flood" >&2
    exit 2
    ;;
esac
rm -rf "$out"
