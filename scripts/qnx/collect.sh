#!/bin/sh
# collect.sh - gets /tmp/evidence ready to copy back to the host.
#
#   sh /tmp/budgetd/scripts/collect.sh
#
# Adds env.txt (OS, CPUs, procnto options: the tick, -U and -P that the
# runbook step 2.6 asks for) and summary.txt (one line per loop.csv:
# releases, misses, longest start delay), then prints the copy command.
# It only reads and adds; it never deletes evidence.

ev=/tmp/evidence

[ -d "$ev" ] || {
    echo "collect: no $ev; run a scenario first" >&2
    exit 1
}

{
    uname -a
    pidin info
    echo "procnto arguments:"
    pidin -p procnto arg
} > "$ev/env.txt" 2>&1

echo "file,releases,misses,max_delay_ns" > "$ev/summary.txt"
find "$ev" -name loop.csv | sort | while read -r f; do
    awk -F, -v f="$f" 'NR>1{n++; if($7>0)m++; if($5>d)d=$5} END{print f "," n+0 "," m+0 "," d+0}' "$f"
done >> "$ev/summary.txt"

cat "$ev/summary.txt"
for v in $(find "$ev" -name verdict.txt | sort); do
    cat "$v"
done
echo "collect: done. On the host: scp -r root@<vm-ip>:$ev evidence/<yyyy-mm-dd>/"
