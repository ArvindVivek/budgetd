#!/bin/sh
# run_probes.sh - runs the three day-1 probes on the QNX VM (docs/day1-probes.md)
# and lists every check that did not pass.
#
#   sh /tmp/budgetd/scripts/run_probes.sh
#
# Expects the probes in /tmp/budgetd/bin. Writes /tmp/evidence/day1/:
#   p1_cputimer.txt, p2_schedset.txt, p3_ipcflood.txt   full probe output
#   p1_overshoot.csv                                    D1 overshoot samples
#   failing.txt                                         PROBE lines not PASS or INFO
# Run as root: the probes change other processes' priorities.

bin=/tmp/budgetd/bin
out=/tmp/evidence/day1

mkdir -p "$out" || exit 1
for p in p1_cputimer p2_schedset p3_ipcflood; do
    if [ ! -x "$bin/$p" ]; then
        echo "run_probes: no $bin/$p; copy build/qnx there first" >&2
        exit 1
    fi
done

uname -a > "$out/env.txt"
pidin info >> "$out/env.txt" 2>&1

for p in p1_cputimer p2_schedset p3_ipcflood; do
    echo "run_probes: $p"
    "$bin/$p" > "$out/$p.txt" 2>&1
    echo "run_probes: $p exited with status $?"
done

grep '^p1,' "$out/p1_cputimer.txt" > "$out/p1_overshoot.csv"
grep -h '^PROBE' "$out/p1_cputimer.txt" "$out/p2_schedset.txt" "$out/p3_ipcflood.txt" |
    grep -v ' PASS \| INFO ' > "$out/failing.txt"

if [ -s "$out/failing.txt" ]; then
    echo "run_probes: these checks did not pass; look each one up in docs/day1-probes.md:"
    cat "$out/failing.txt"
else
    echo "run_probes: every check passed"
fi
