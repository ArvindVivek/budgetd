#!/bin/sh
# redteam_judge.sh - runs every attack in a queue against budgetd on the VM
# and judges each one by the loop's deadline record (scenario S10).
#
#   sh /tmp/budgetd/scripts/redteam_judge.sh QUEUE_DIR
#
# QUEUE_DIR holds NNN.hog files (host/redteam prescreen output, or
# tests/attacks for the final pass). Each attack gets a fresh budgetd, group
# "hungry" (2 ms every 10 ms) and a 60 s loop; an attack that uses `send`
# also gets the S11 arm (c) server setup, since that is the setup budgetd
# claims to hold under.
#
# Writes /tmp/evidence/redteam.csv:
#   id,file,releases,misses,max_delay_ns,rule_ns,breach
# breach is 1 when the loop missed a deadline or its longest start delay
# went over the rule: B (7.2 ms), or B + S + R_cap (12.7 ms) for attacks
# that make new threads or raise priority (design 5.3). Per-attack loop CSVs
# and event logs go to /tmp/evidence/redteam/<id>/.

bin=/tmp/budgetd/bin
queue=${1:-}
csv=/tmp/evidence/redteam.csv

RULE_B=7200000
RULE_ESCAPE=12700000
SECONDS_PER_ATTACK=60

die() {
    echo "redteam_judge: $*" >&2
    exit 1
}

[ -n "$queue" ] || die "usage: sh redteam_judge.sh QUEUE_DIR"
[ -d "$queue" ] || die "no directory $queue"
[ -x "$bin/budgetd" ] || die "no $bin/budgetd; copy build/qnx there first"
mkdir -p /tmp/evidence/redteam || die "cannot make /tmp/evidence/redteam"
echo "id,file,releases,misses,max_delay_ns,rule_ns,breach" > "$csv"

total=0
breaches=0
for f in "$queue"/*.hog; do
    [ -f "$f" ] || continue
    name=${f##*/}
    id=${name%.hog}
    out=/tmp/evidence/redteam/$id
    mkdir -p "$out" || die "cannot make $out"

    rule=$RULE_B
    if grep -E -q 'spawn|thread|fork|setprio' "$f"; then
        rule=$RULE_ESCAPE
    fi

    rm -f /dev/shmem/budgetd.journal
    "$bin/budgetd" > "$out/budgetd.log" 2>&1 &
    bd=$!
    n=0
    while [ ! -e /dev/budget/ctl ]; do
        n=$((n + 1))
        [ "$n" -gt 10 ] && die "budgetd did not start (see $out/budgetd.log)"
        sleep 1
    done
    cat /dev/budget/events > "$out/events.log" &
    ev=$!

    "$bin/budget" create hungry -w 10ms -b 2ms || die "$id: budget create failed"
    sp=
    if grep -q 'send' "$f"; then
        # Every send names some server; serve all the names this file uses.
        for s in $(awk '{for(i=1;i<NF;i++) if($i=="send") print $(i+1)}' "$f" | sort -u); do
            "$bin/srv" "$s" >> "$out/srv.txt" 2>&1 &
            sp="$sp $!"
        done
        sleep 1
        "$bin/budget" create shared -w 10ms -b 2ms --demote-senders ||
            die "$id: budget create shared failed"
        for p in $sp; do
            "$bin/budget" join shared -s "$p" || die "$id: budget join shared failed"
        done
    fi

    "$bin/loop" -s "$SECONDS_PER_ATTACK" -o "$out/loop.csv" > "$out/loop.txt" 2>&1 &
    lp=$!
    sleep 1
    "$bin/budget" run -g hungry -- "$bin/hog" "$f" > "$out/hog.txt" 2>&1 &
    hp=$!
    wait "$lp"
    wait "$hp"

    for p in $sp; do
        kill "$p" 2> /dev/null
        wait "$p" 2> /dev/null
    done
    kill "$ev" 2> /dev/null
    kill "$bd" 2> /dev/null
    wait "$bd" 2> /dev/null
    wait "$ev" 2> /dev/null
    rm -f /dev/shmem/budgetd.journal

    [ -s "$out/loop.csv" ] || die "$id: no loop.csv (see $out/loop.txt)"
    set -- $(awk -F, 'NR>1{n++; if($7>0)m++; if($5>d)d=$5} END{print n+0, m+0, d+0}' "$out/loop.csv")
    breach=0
    if [ "$2" -gt 0 ] || [ "$3" -gt "$rule" ]; then
        breach=1
        breaches=$((breaches + 1))
    fi
    total=$((total + 1))
    echo "$id,$name,$1,$2,$3,$rule,$breach" >> "$csv"
    echo "$id: $1 releases, $2 misses, longest start delay $3 ns (rule $rule ns), breach=$breach"
done

echo "redteam_judge: $total attacks, $breaches breaches; results in $csv"
