#!/bin/sh
# run_probes.sh - runs the day-1 probes D1 to D4 on the QNX guest (docs/day1-probes.md)
# and lists every check that did not pass.
#
#   sh /tmp/budgetd/scripts/run_probes.sh
#
# Expects the probes in /tmp/budgetd/bin. Writes /tmp/evidence/day1/:
#   p1_cputimer.txt, p2_schedset.txt, p3_ipcflood.txt,
#   p4_timergrid.txt                                    PROBE lines of each probe
#   p1_overshoot.csv, p4_overshoot.csv                  D1 and D4 overshoot samples
#   failing.txt                                         PROBE lines not PASS or INFO
# Run as root: the probes change other processes' priorities.

bin=/tmp/budgetd/bin
out=/tmp/evidence/day1

mkdir -p "$out" || exit 1
for p in p1_cputimer p2_schedset p3_ipcflood p4_timergrid; do
    if [ ! -x "$bin/$p" ]; then
        echo "run_probes: no $bin/$p; copy build/qnx there first" >&2
        exit 1
    fi
done

uname -a > "$out/env.txt"
pidin info >> "$out/env.txt" 2>&1

for p in p1_cputimer p2_schedset p3_ipcflood p4_timergrid; do
    echo "run_probes: $p"
    "$bin/$p" > "$out/$p.txt" 2>&1
    echo "run_probes: $p exited with status $?"
done

grep '^p1,' "$out/p1_cputimer.txt" > "$out/p1_overshoot.csv"
grep '^p4,' "$out/p4_timergrid.txt" > "$out/p4_overshoot.csv"
# The CSV rows now live in the .csv files; keep only the PROBE lines in the text.
for p in p1_cputimer p4_timergrid; do
    grep -v '^p[14],' "$out/$p.txt" > "$out/$p.tmp" && mv "$out/$p.tmp" "$out/$p.txt"
done
grep -h '^PROBE' "$out/p1_cputimer.txt" "$out/p2_schedset.txt" "$out/p3_ipcflood.txt"     "$out/p4_timergrid.txt" |
    grep -v ' PASS \| INFO ' > "$out/failing.txt"

if [ -s "$out/failing.txt" ]; then
    echo "run_probes: these checks did not pass; look each one up in docs/day1-probes.md:"
    cat "$out/failing.txt"
else
    echo "run_probes: every check passed"
fi
