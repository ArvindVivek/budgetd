#!/bin/sh
# full_run.sh - every scenario, then the attack programs, on the QNX guest.
#
#   sh /tmp/budgetd/scripts/full_run.sh
#
# About 75 minutes. S0 first: it measures J0 for this boot and every later
# rule is computed from it. A scenario that cannot run prints
# SCENARIO_ERROR and the rest go on. The last line is FULL_DONE.
sc=${0%/*}
. "$sc/pack.sh"
ev_root=${BUDGETD_EVIDENCE:-/tmp/evidence}
mkdir -p "$ev_root"
# io-sock (the network stack) crashed twice in earlier heavy runs; the run records
# what it was set to and that the same process is still there at the end
# (design 5.3.4, item 5). IOSOCK_PER_CPU_TIMERS=0 or 1 sets net.inet.tcp.per_cpu_timers.
[ -n "${IOSOCK_PER_CPU_TIMERS:-}" ] && sysctl "net.inet.tcp.per_cpu_timers=$IOSOCK_PER_CPU_TIMERS" > /dev/null 2>&1
{
    echo "net.inet.tcp.per_cpu_timers at the start: $(sysctl -n net.inet.tcp.per_cpu_timers 2>&1)"
    echo "io-sock at the start: $(pidin -p io-sock | sed -n 2p)"
} > "$ev_root/iosock.txt"
for s in S0 S1 S2 S2T S4 S5 S6 S7 S8 S9 S11; do
    sh "$sc/run_scenario.sh" "$s" || echo "SCENARIO_ERROR $s"
    pack_tree "$ev_root"
done
for q in attacks model random; do
    [ -d "/tmp/budgetd/$q" ] || continue
    sh "$sc/redteam_judge.sh" "/tmp/budgetd/$q" "$q" || echo "SCENARIO_ERROR $q"
    pack_tree "$ev_root"
done
{
    echo "io-sock at the end: $(pidin -p io-sock | sed -n 2p)"
    echo "files in /data/var/dumper at the end: $(ls /data/var/dumper 2> /dev/null | wc -l)"
} >> "$ev_root/iosock.txt"
sh "$sc/collect.sh" > /tmp/evidence/collect.txt 2>&1
echo "hog processes left: $(pidin -F '%n' | grep -c 'bin/hog')"
echo FULL_DONE
