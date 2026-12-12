#!/bin/bash
# The Budgetd demo take ("Three attacks", doc 15 section 2.2): one continuous screen recording of three guest
# shells on the QNX 8.0 guest. Writes video/footage/take.mp4 and take.events.json. See video/take/README.md.
#
# Run in WSL (Ubuntu), with the guest up and the programs deployed:
#   GUEST_CPUS=4 ~/bin/qnx-guest.sh start budgetd 2302
#   (cd ~/qnx/budgetd && make qnx && scripts/host/guest.sh deploy)
#   bash ".../budgetd/video/take/demo.sh"      # RUN_DIR defaults to ~/qnx/budgetd (the built clone)
#   ~/bin/qnx-guest.sh stop budgetd
# No model calls. TAKE_OUT=<temp folder> rehearses without touching the committed take.
#
# The dwells (take_pause) set how long each paragraph's footage is; doc 15's map lists the seconds.
set -uo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

# ---------- look (doc 15 section 2.2 and video/src/kit/theme.ts) ----------
TAKE_FONT="Roboto Mono"
TAKE_FONT_SIZE=27           # 128 x 32 cells of 22 x 49 px on the 2880 x 1620 display. At the full line height
                            # every glyph fits its cell: at 30 with scaleHeight 0.9 (118 x 32 cells of 24 x 49)
                            # the descenders overhung the row below and left fragments where text was redrawn.
TAKE_SCALE_HEIGHT=1.0
TAKE_BG="#141414"
TAKE_FG="#f3f1ec"
TAKE_CURSOR="#ffb000"
TAKE_PALETTE=('#1f1f1f' '#f0624d' '#7ed491' '#ffb000' '#6fa8dc' '#c39bd3' '#6fa8dc' '#d8d5ce'
              '#8f8b84' '#f0624d' '#7ed491' '#ffc233' '#8fbde6' '#d4b3e0' '#8fbde6' '#f3f1ec')
TAKE_PS1='$ '
TAKE_TYPE_MIN_MS=45         # about 16 characters a second, with jitter (doc 15: 14 to 18)
TAKE_TYPE_MAX_MS=80
TAKE_MAX_MB=60
TAKE_TMUX_CONF="$HERE/tmux.conf"
TAKE_RC="$HERE/rc.sh"
: "${RUN_DIR:=$HOME/qnx/budgetd}"
. "$HERE/lib.sh"
. "$HERE/rc.sh"

guest true 2>/dev/null || take_die "the QNX guest does not answer on port $BUDGETD_SSH_PORT: GUEST_CPUS=4 ~/bin/qnx-guest.sh start budgetd $BUDGETD_SSH_PORT"
guest 'ls /tmp/budgetd/bin/budgetd /tmp/budgetd/bin/budget /tmp/budgetd/bin/loop /tmp/budgetd/bin/hog /tmp/budgetd/bin/srv' >/dev/null 2>&1 \
  || take_die "the programs are not on the guest: (cd ~/qnx/budgetd && make qnx && scripts/host/guest.sh deploy)"
# Doc 15: before frame 0 no budgetd runs, no journal is left in /dev/shmem, per_cpu_timers is 0. The take's
# folder holds the two attack files. hog8.hog gives its eight threads priority 30 and the take runs it with
# its main thread at 31 (hog -p 31). With "spawn 8 inherit" the main thread waits READY behind its first spinning
# FIFO thread on CPU 1: one thread starts, not eight, and slay cannot end it (day1-probes.md, D5).
guest 'slay -f budgetd hog srv loop >/dev/null 2>&1; sleep 1; rm -f /dev/shmem/budgetd.journal
  sysctl -w net.inet.tcp.per_cpu_timers=0 >/dev/null
  rm -rf /tmp/take && mkdir -p /tmp/take && cd /tmp/take &&
  echo "spawn 8 prio 30 { repeat forever { spin 10ms } }" > hog8.hog &&
  printf "%s\n" "thread { send budsrv forever 2ms }" "send budsrv forever 2ms" > flood.hog' \
  || take_die "could not prepare /tmp/take on the guest"
[ -z "$(guest 'pidin -F "%N" | grep -E "budgetd|/hog|/srv|/loop"')" ] || take_die "budgetd, hog, srv or loop still runs on the guest"

# ---------- helpers ----------
P_RE='qnx# '
# Waits until the last non-empty line of a pane is a bare prompt (the command has finished).
last_line_is_prompt() { tm capture-pane -p -t "$1" | sed '/^[[:space:]]*$/d' | tail -1 | grep -Eq "^qnx# *$"; }
wait_idle() { # pane [timeout]
  local end=$((SECONDS + ${2:-20}))
  until last_line_is_prompt "$1"; do
    [ $SECONDS -gt $end ] && take_die "pane $1 did not return to its prompt"
    sleep 0.05
  done
}
# Lines of a pane (screen and scrollback, wrapped lines joined) matching a regex.
count_in() { tm capture-pane -p -J -t "$1" -S -3000 | grep -Ec -- "$2"; }
wait_count() { # pane regex count [timeout]: waits until the pane holds at least <count> lines matching
  local end=$((SECONDS + ${4:-30}))
  until [ "$(count_in "$1" "$2")" -ge "$3" ]; do
    [ $SECONDS -gt $end ] && take_die "timed out waiting for line $3 of /$2/ in pane $1"
    sleep 0.05
  done
}
# Pane C must hold its one line: a counter line wider than the pane would wrap and scroll instead.
c_one_line() { [ "$(tm capture-pane -p -t "$C" | sed '/^[[:space:]]*$/d' | wc -l)" -eq 1 ] || take_die "pane C holds more than one line"; }
# The priority pane C shows now ("30f", "5f") when all the busy threads share one priority, or "".
prio_now() {
  local l
  l=$(tm capture-pane -p -t "$C" | sed '/^[[:space:]]*$/d' | tail -1)
  [ "$(grep -Eo 'threads? at priority' <<<"$l" | wc -l)" -eq 1 ] || return 0
  grep -Eo 'threads? at priority [0-9]+[a-z]' <<<"$l" | grep -Eo '[0-9]+[a-z]$'
}
wait_prio() { # prio [timeout]: waits until pane C's last line reads <prio>
  local end=$((SECONDS + ${2:-15}))
  until [ "$(prio_now)" = "$1" ]; do
    [ $SECONDS -gt $end ] && take_die "pane C never showed priority $1 (last: $(prio_now))"
    sleep 0.03
  done
}
RESULT_RE='loop: [0-9]+ jobs, [0-9]+ missed the deadline'
MISSED_RE='[0-9]+ missed the deadline'
type_wait() { take_type "$1" "$2"; wait_idle "$1" "${3:-20}"; }

# ---------- panes ----------
take_start
A=$TAKE_PANE0
take_title "$A" "CONTROL LOOP"
# A spans the width so the loop's result line (about 95 characters) never wraps; B and C share the rows below.
B=$(take_split v 65 "OPERATOR")
C=$(take_split h 50 "NEIGHBOUR'S BUSY THREADS: PRIORITY NOW (PIDIN)")
tm resize-pane -t "$A" -y 10
tm resize-pane -t "$B" -x 72          # the shell's 70-character job report ("[1] + Done ...") fits on one line
# Off camera: a guest shell in each pane; in C the priority counter of doc 15 (pidin, every 0.25 s), here
# rewriting one line in place and counting only the neighbour's busy threads (READY or RUNNING), so its
# sleeping watchdog thread (63) and its waiting main thread (31) stay out of the count.
for p in "$A" "$B" "$C"; do take_send "$p" "clear; guest_shell"; done
for p in "$A" "$B" "$C"; do take_wait_for "$p" 'qnx# *$' 20; done
take_send "$C" "printf '\033[H\033[2J'; while :; do pidin | awk '\$3 ~ /hog\$/ && \$5 ~ /READY|RUNNING/ {n[\$4]++} END {s = \"\"; for (p in n) s = s sprintf(\"%d thread%s at priority %s  \", n[p], n[p] == 1 ? \"\" : \"s\", p); if (s == \"\") s = \"no busy threads\"; printf \"\r%-54s\", s}'; sleep 0.25; done"
for p in "$A" "$B"; do take_clear "$p"; take_wait_for "$p" 'qnx# *$' 10; done
take_wait_for "$C" 'no busy threads' 15
take_log "panes: A $(tm display -p -t "$A" '#{pane_width}x#{pane_height}'), B $(tm display -p -t "$B" '#{pane_width}x#{pane_height}'), C $(tm display -p -t "$C" '#{pane_width}x#{pane_height}')"
take_focus "$A"
sleep 0.5

take_record_start
take_pause 1.2

# ---- 1. A: the loop alone ----
take_mark base-start
take_type "$A" "loop -s 5"
take_mark base-cmd --line "$A" 'qnx# loop -s 5$'
wait_count "$A" "$RESULT_RE" 1 20
wait_idle "$A"
take_mark base-done --line "$A" "$RESULT_RE" --value "$A" "$RESULT_RE" "$MISSED_RE"
take_pause 2.5

# ---- 2. A: the loop for 10 s; 3. B: the neighbour ----
take_type "$A" "loop -s 10"
take_mark r1-loop --line "$A" 'qnx# loop -s 10$'
take_wait_for "$A" 'loop: pid [0-9]+, priority 20, cpu 1, 1000 jobs' 10
take_pause 0.4
type_wait "$B" "cat hog8.hog"
take_mark hog-file --line "$B" '^spawn 8 prio 30'
take_type "$B" "hog -p 31 hog8.hog &"
take_mark hog-start --line "$B" 'qnx# hog -p 31 hog8.hog &'
take_wait_for "$C" '8 threads at priority 30f' 10
take_mark hog-prio --line "$C" '8 threads at priority 30f'
c_one_line
take_pause 4.6
# ---- 4. B: stop the neighbour; the loop prints its count ----
take_type "$B" "slay hog"
take_mark hog-stop --line "$B" 'qnx# slay hog$'
wait_count "$A" "$RESULT_RE" 2 20
wait_idle "$A"
take_mark r1-done --match "$A" "$RESULT_RE" "$MISSED_RE" --value "$A" "$RESULT_RE" "$MISSED_RE"
take_mark r1-line --line "$A" "$RESULT_RE"
take_pause 3.0

# ---- 5. B: budgetd, the cap, the neighbour under it ----
take_type "$B" "budgetd &"
take_wait_for "$B" 'budgetd: ready' 10
wait_idle "$B" 10
take_type "$B" "budget create hungry -w 10ms -b 2ms"
take_mark cap-create --match "$B" 'qnx# budget create hungry -w 10ms -b 2ms' '-w 10ms -b 2ms'
wait_idle "$B"
take_pause 1.0
take_type "$B" "budget run -g hungry -- hog -p 31 hog8.hog &"
take_mark cap-run --line "$B" 'qnx# budget run -g hungry -- hog -p 31 hog8.hog &'
take_wait_for "$B" 'hog: pid [0-9]+ running hog8.hog' 10
take_pause 1.5

# ---- 6. A: the loop beside the capped neighbour ----
take_type "$A" "loop -s 10"
take_mark r1b-loop --line "$A" 'qnx# loop -s 10$'
wait_count "$A" "$RESULT_RE" 3 25
wait_idle "$A"
take_mark r1b-done --match "$A" "$RESULT_RE" "$MISSED_RE" --value "$A" "$RESULT_RE" "$MISSED_RE"
take_mark r1b-line --line "$A" "$RESULT_RE"
take_pause 3.0

# ---- 7. B: what budgetd reports ----
take_type "$B" "clear"
take_pause 0.4
# Two keys only: `state` alternates within each 10 ms window (poll while the allowance lasts, demoted after
# it), so one reading of it says nothing about the program; the demotion count does.
take_type "$B" "grep -E 'bg_prio|demotions' /dev/budget/hungry"
wait_idle "$B"
take_mark status --block "$B" '^bg_prio=' '^demotions='
take_mark status-prio --line "$B" '^bg_prio='
take_mark status-dem --line "$B" '^demotions='
take_pause 4.5

# ---- 8. B: the window stretched to 1 s ----
type_wait "$B" "slay hog"
type_wait "$B" "budget delete hungry"
take_mark deleted --line "$B" 'qnx# budget delete hungry$'
take_type "$B" "budget create hungry -w 1s -b 500ms"
take_mark slow-create --match "$B" 'qnx# budget create hungry -w 1s -b 500ms' '-w 1s -b 500ms'
wait_idle "$B"
take_pause 0.8
take_type "$B" "budget run -g hungry -- hog -p 31 hog8.hog &"
take_mark slow-run --line "$B" 'qnx# budget run -g hungry -- hog -p 31 hog8.hog &'
wait_prio 5f 15
read -r -a CBOX < <(take_cellbox "$C" 0 0 "$(tm display -p -t "$C" '#{pane_width}')" "$(tm display -p -t "$C" '#{pane_height}')")
take_mark slow-flip --box "${CBOX[@]}" --value "$C" 'threads? at priority' '[0-9]+f'
# Every change of pane C's last line from here to the kill is a mark (flip1, flip2, ...): the film's window
# strip moves in step with them.
nflip=0; last=5f; end=$((SECONDS + 7))
while [ $SECONDS -lt $end ]; do
  now=$(prio_now)
  if [ -n "$now" ] && [ "$now" != "$last" ]; then
    nflip=$((nflip + 1)); last=$now
    take_mark "flip$nflip" --value "$C" 'threads? at priority' '[0-9]+f'
  fi
  sleep 0.02
done

# ---- 9. B: kill budgetd while the neighbour is lowered ----
TAKE_NO_ENTER=1 take_type "$B" "slay -f -s SIGKILL budgetd"
# Enter on the next change to 5f: the group is spent and every thread is at the background priority.
until [ "$(prio_now)" = 30f ]; do sleep 0.02; done
until [ "$(prio_now)" = 5f ]; do sleep 0.02; done
sleep 0.15
_x xdotool key Return
take_mark kill9 --line "$B" 'qnx# slay -f -s SIGKILL budgetd'
take_pause 1.2
[ "$(prio_now)" = 5f ] || take_die "after the kill pane C does not read 5f"
take_mark stuck --box "${CBOX[@]}" --value "$C" 'threads? at priority' '[0-9]+f'
take_pause 3.0
[ "$(prio_now)" = 5f ] || take_die "the threads did not stay at 5 after the kill"
take_mark stuck-end
c_one_line

# ---- 10. B: budgetd again; the journal restores the threads ----
take_type "$B" "budgetd &"
wait_prio 30f 10
take_mark restored --box "${CBOX[@]}" --value "$C" 'threads? at priority' '[0-9]+f'
take_wait_for "$B" 'budgetd: ready' 10
wait_idle "$B" 10
take_pause 2.0

# ---- 11. B: the group is gone ----
type_wait "$B" "ls /dev/budget"
take_mark no-group --block "$B" 'qnx# ls /dev/budget$' '(^| )events *$'
take_pause 3.5

# ---- 12. B: the flood through a shared server ----
take_type "$B" "clear"
take_pause 0.3
type_wait "$B" "slay hog"
take_type "$B" 'srv budsrv & SRV=$!'
take_wait_for "$B" 'srv: pid [0-9]+ serving "budsrv"' 10
wait_idle "$B"
type_wait "$B" "cat flood.hog"
take_mark flood-file --block "$B" '^thread [{] send budsrv' '^send budsrv forever 2ms'
take_pause 2.5
type_wait "$B" "budget create hungry -w 10ms -b 500us"
type_wait "$B" "budget create shared -w 10ms -b 500us"
type_wait "$B" 'budget join shared -s $SRV'
take_type "$B" "budget run -g hungry -- hog flood.hog &"
take_mark flood-run --line "$B" 'qnx# budget run -g hungry -- hog flood.hog &'
take_wait_for "$B" 'hog: pid [0-9]+ running flood.hog' 10
take_pause 1.0

# ---- 13. A: the loop beside the flood; B stops the flood after 5 s ----
take_type "$A" "loop -s 5"
take_mark r2-loop --line "$A" 'qnx# loop -s 5$'
take_pause 3.8
take_type "$B" "slay hog"
take_mark flood-stop --line "$B" 'qnx# slay hog$'
wait_count "$A" "$RESULT_RE" 4 20
wait_idle "$A"
take_mark r2-done --match "$A" "$RESULT_RE" "$MISSED_RE" --value "$A" "$RESULT_RE" "$MISSED_RE"
take_mark r2-line --line "$A" "$RESULT_RE"
wait_idle "$B"
take_pause 3.0

# ---- 14. B: lower the senders too ----
take_type "$B" "clear"
take_pause 0.3
type_wait "$B" "budget delete shared"
take_type "$B" "budget create shared -w 10ms -b 500us --demote-senders"
take_mark senders --match "$B" 'qnx# budget create shared .*--demote-senders' '--demote-senders'
wait_idle "$B"
take_pause 0.8
type_wait "$B" 'budget join shared -s $SRV'
take_type "$B" "budget run -g hungry -- hog flood.hog &"
take_mark flood-run2 --line "$B" 'qnx# budget run -g hungry -- hog flood.hog &'
take_wait_for "$B" 'hog: pid [0-9]+ running flood.hog' 10
take_pause 1.0

# ---- 15. A: the loop beside the flood with the senders lowered ----
take_type "$A" "loop -s 5"
take_mark r2b-loop --line "$A" 'qnx# loop -s 5$'
wait_count "$A" "$RESULT_RE" 5 20
wait_idle "$A"
take_mark r2b-done --match "$A" "$RESULT_RE" "$MISSED_RE" --value "$A" "$RESULT_RE" "$MISSED_RE"
take_mark r2b-line --line "$A" "$RESULT_RE"
take_pause 3.5
c_one_line
take_mark end
take_record_stop

guest 'slay -f hog srv loop budgetd >/dev/null 2>&1; rm -f /dev/shmem/budgetd.journal' 2>/dev/null
exit 0
