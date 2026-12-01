#!/bin/sh
# redteam_judge.sh - runs every attack in a queue against budgetd on the QNX
# guest and judges each one by the loop's deadline record (scenario S10).
#
#   sh /tmp/budgetd/scripts/redteam_judge.sh QUEUE_DIR [NAME]
#
# QUEUE_DIR holds *.hog files (host/redteam prescreen output, or
# tests/attacks for the final pass). NAME (default "redteam") names the
# result: /tmp/evidence/NAME.csv and /tmp/evidence/NAME/<id>/.
#
# Each attack gets a fresh budgetd, a 60 s loop with the canary next to it,
# and the setup the simulator's prescreen uses (design 5.3):
#   no `send` in the file   group "hungry", 2 ms every 10 ms
#   `send` in the file      "hungry" and "shared", 0.5 ms every 10 ms each,
#                           every named server a member of "shared" with
#                           --demote-senders (S11 arm (c))
# The rule is computed for those groups from the J0 that scenario S0 measured
# on this boot (lib.sh): B, or B + S + P + R_cap for an attack that makes new
# threads or processes or raises a priority.
#
# CSV: id,file,setup,releases,misses,max_delay_ns,rule_ns,breach,
#      canary_max_late_ns,canary_skipped_ticks
# breach is 1 when the loop missed a deadline or its longest start delay
# went over the rule. Nothing is excused here: a breach in a minute where the
# canary was late too is still a breach in this file, and the two canary
# columns are there so that the report can say so.

. "${0%/*}/lib.sh"
queue=${1:-}
name=${2:-redteam}
csv=$ev_root/$name.csv
SECONDS_PER_ATTACK=${ATTACK_SECS:-60}

[ -n "$queue" ] || die "usage: sh redteam_judge.sh QUEUE_DIR [NAME]"
[ -d "$queue" ] || die "no directory $queue"
[ -x "$bin/budgetd" ] || die "no $bin/budgetd; copy build/qnx there first"
j0_load
mkdir -p "$ev_root/$name" || die "cannot make $ev_root/$name"
echo "id,file,setup,releases,misses,max_delay_ns,rule_ns,breach,canary_max_late_ns,canary_skipped_ticks" > "$csv"

total=0
breaches=0
for f in "$queue"/*.hog; do
    [ -f "$f" ] || continue
    file=${f##*/}
    id=${file%.hog}
    out=$ev_root/$name/$id
    rm -rf "$out"
    need_space 12000
    mkdir -p "$out" || die "cannot make $out"
    cp "$f" "$out/$file"

    start_budgetd
    sp=
    if grep -v '^[[:space:]]*#' "$f" | grep -q 'send'; then
        setup=s11c
        "$bin/budget" create hungry -w 10ms -b 500us || die "$id: budget create failed"
        # Every send names some server; serve all the names this file uses.
        for s in $(grep -v '^[[:space:]]*#' "$f" |
            awk '{for(i=1;i<NF;i++) if($i=="send") print $(i+1)}' | sort -u); do
            "$bin/srv" "$s" >> "$out/srv.txt" 2>&1 &
            sp="$sp $!"
        done
        sleep 1
        "$bin/budget" create shared -w 10ms -b 500us --demote-senders ||
            die "$id: budget create shared failed"
        for p in $sp; do
            "$bin/budget" join shared -s "$p" || die "$id: budget join shared failed"
        done
    else
        setup=s2
        "$bin/budget" create hungry -w 10ms -b 2ms || die "$id: budget create failed"
    fi
    rules_from_bound
    rule=$rule_b
    if grep -v '^[[:space:]]*#' "$f" | grep -E -q 'spawn|thread|fork|setprio'; then
        rule=$rule_escape
    fi

    start_loop "$SECONDS_PER_ATTACK"
    sleep 1
    "$bin/budget" run -g hungry -- "$bin/hog" "$f" > "$out/hog.txt" 2>&1 &
    hp=$!
    wait_loop
    cat /dev/budget/hungry > "$out/group_end.txt" 2>&1
    end_proc $(slay -p hog 2> /dev/null)
    wait "$hp" 2> /dev/null
    # Word splitting is wanted: one pid per server.
    end_proc $sp
    stop_budgetd

    [ -s "$out/loop.csv" ] || die "$id: no loop.csv (see $out/loop.txt)"
    set -- $(loop_stats) $(canary_stats)
    breach=0
    if [ "$2" -gt 0 ] || [ "$3" -gt "$rule" ]; then
        breach=1
        breaches=$((breaches + 1))
    fi
    total=$((total + 1))
    echo "$id,$file,$setup,$1,$2,$3,$rule,$breach,$5,$6" >> "$csv"
    pack_tree "$out"
    echo "$id ($setup): $1 releases, $2 misses, longest start delay $3 ns (rule $rule ns), breach=$breach; canary latest $5 ns"
done

echo "redteam_judge: $total attacks, $breaches breaches; results in $csv"
