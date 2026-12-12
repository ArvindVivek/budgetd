# Bash library for recording the film's demo "take": one continuous pixel recording of a real terminal
# session on a virtual X display (Xvfb) inside WSL or Linux, plus an events log the film's overlays read.
# A per-film script (video/take/demo.sh) sources this file, sets the theme variables, then:
#
#   take_start                         # display + themed full-screen xterm running a tmux server
#   right=$(take_split h 50 "guest")   # pane layout
#   take_record_start                  # ffmpeg starts; t0 = wallclock of the first frame
#   take_type "$TAKE_PANE0" "guest uname -a"
#   take_wait_for "$TAKE_PANE0" 'QNX' 10
#   take_mark uname "Running QNX 8.0" --line "$TAKE_PANE0" 'QNX'
#   take_record_stop                   # writes footage/take.mp4 and footage/take.events.json
#
# Every process this file starts (Xvfb, xterm, the tmux server, ffmpeg) is killed by an EXIT trap, also on
# failure or Ctrl-C. Nothing else is touched. See video/take/README.md for the formats.
#
# Needs: Xvfb, xterm, tmux, ffmpeg (with x11grab and libx264), ffprobe, xdotool, xwininfo (x11-utils), node.

# ---------- settings (override before take_start) ----------
TAKE_LIB_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
: "${TAKE_DISPLAY:=:78}"
: "${TAKE_W:=2880}"
: "${TAKE_H:=1620}"
: "${TAKE_FPS:=30}"
: "${TAKE_OUT:=$TAKE_LIB_DIR/../footage}"   # take.mp4 and take.events.json go here
: "${RUN_DIR:=$HOME/qnx/budgetd}"            # the shells in the take start here (the built product)
: "${TAKE_CRF:=16}"                          # final encode quality (lower = better, bigger)
: "${TAKE_MAX_MB:=100}"                      # the final encode is redone at a higher CRF until it is under this
# Theme. TAKE_PALETTE holds the 16 ANSI colours, 0-15, as #rrggbb.
: "${TAKE_FONT:=IBM Plex Mono}"
: "${TAKE_FONT_SIZE:=22}"
: "${TAKE_BORDER:=24}"                       # xterm inner padding, pixels
: "${TAKE_SCALE_HEIGHT:=1.0}"                # xterm line height factor (0.9 to 1.5): fits more rows of a tall font
: "${TAKE_BG:=#111111}"
: "${TAKE_FG:=#eeeeee}"
: "${TAKE_CURSOR:=#eeeeee}"
: "${TAKE_PS1:=\$ }"                         # bash PS1 of every pane; keep it short, no user@host, no paths
: "${TAKE_TMUX_CONF:=}"                      # per-film tmux.conf (status line, pane borders), sourced last
: "${TAKE_RC:=}"                             # per-film bash file sourced by every pane (functions, env)
: "${TAKE_TYPE_MIN_MS:=45}"                  # typing pace per character, uniform in [min, max]
: "${TAKE_TYPE_MAX_MS:=110}"
if ! declare -p TAKE_PALETTE >/dev/null 2>&1; then
  TAKE_PALETTE=('#1d1f21' '#cc6666' '#b5bd68' '#f0c674' '#81a2be' '#b294bb' '#8abeb7' '#c5c8c6'
                '#666666' '#d54e53' '#b9ca4a' '#e7c547' '#7aa6da' '#c397d8' '#70c0b1' '#eaeaea')
fi

TAKE_SOCK="take-$$"
TAKE_TMP=""
TAKE_XVFB_PID=""
TAKE_XTERM_PID=""
TAKE_FFMPEG_PID=""
TAKE_WID=""
TAKE_T0=""
TAKE_PANE0=""
TAKE_CW=0; TAKE_CH=0; TAKE_X0=0; TAKE_Y0=0; TAKE_ROW_OFF=0

take_die() { printf '\nTAKE FAILED: %s\n\n' "$*" >&2; exit 1; }
take_log() { printf '[take %6.2f] %s\n' "$(_take_now)" "$*" >&2; }
_take_now() { if [ -n "$TAKE_T0" ]; then echo "$EPOCHREALTIME - $TAKE_T0" | awk '{printf "%.3f", $1 - $3}'; else echo 0; fi; }
tm() { tmux -L "$TAKE_SOCK" "$@"; }
_x() { DISPLAY="$TAKE_DISPLAY" "$@"; }

# ---------- cleanup: always runs ----------
_take_cleanup() {
  local rc=$?
  trap - EXIT INT TERM
  if [ "$rc" -ne 0 ] && [ -n "$TAKE_TMP" ] && tmux -L "$TAKE_SOCK" has-session 2>/dev/null; then
    # Evidence for the failure: each pane's text and a screenshot, kept in $TAKE_TMP.
    local p
    for p in $(tmux -L "$TAKE_SOCK" list-panes -s -t take -F '#{pane_id}'); do
      tmux -L "$TAKE_SOCK" capture-pane -p -t "$p" -S -100 >"$TAKE_TMP/pane-${p#%}.txt"
    done
    ffmpeg -hide_banner -loglevel error -nostdin -f x11grab -video_size "${TAKE_W}x${TAKE_H}" -i "$TAKE_DISPLAY" -frames:v 1 -y "$TAKE_TMP/failed.png" 2>/dev/null
    TAKE_KEEP_TMP=1
    echo "take: pane text and a screenshot of the failure are in $TAKE_TMP" >&2
  fi
  if [ -n "$TAKE_FFMPEG_PID" ] && kill -0 "$TAKE_FFMPEG_PID" 2>/dev/null; then
    kill -INT "$TAKE_FFMPEG_PID" 2>/dev/null; sleep 1; kill -KILL "$TAKE_FFMPEG_PID" 2>/dev/null
  fi
  tmux -L "$TAKE_SOCK" kill-server 2>/dev/null
  [ -n "$TAKE_XTERM_PID" ] && kill "$TAKE_XTERM_PID" 2>/dev/null
  if [ -n "$TAKE_XVFB_PID" ]; then
    kill "$TAKE_XVFB_PID" 2>/dev/null
    for _ in 1 2 3 4 5 6 7 8 9 10; do kill -0 "$TAKE_XVFB_PID" 2>/dev/null || break; sleep 0.1; done
    kill -KILL "$TAKE_XVFB_PID" 2>/dev/null
  fi
  wait 2>/dev/null
  if [ -n "$TAKE_TMP" ] && [ -z "${TAKE_KEEP_TMP:-}" ]; then rm -rf "$TAKE_TMP"; fi
  [ "$rc" -ne 0 ] && echo "take: stopped with status $rc; every take process was killed" >&2
  exit "$rc"
}
trap _take_cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

# ---------- display, terminal, tmux ----------
take_start() {
  local c
  for c in Xvfb xterm tmux ffmpeg ffprobe xdotool xwininfo xdpyinfo node; do
    command -v "$c" >/dev/null || take_die "$c is not installed"
  done
  local n=${TAKE_DISPLAY#:}
  [ -e "/tmp/.X${n}-lock" ] && take_die "display $TAKE_DISPLAY is in use (/tmp/.X${n}-lock); stop it or set TAKE_DISPLAY"
  TAKE_TMP=$(mktemp -d /tmp/take.XXXXXX)
  mkdir -p "$TAKE_OUT"

  Xvfb "$TAKE_DISPLAY" -screen 0 "${TAKE_W}x${TAKE_H}x24" -nolisten tcp -dpi 96 >"$TAKE_TMP/xvfb.log" 2>&1 &
  TAKE_XVFB_PID=$!
  for _ in $(seq 50); do _x xdpyinfo >/dev/null 2>&1 && break; sleep 0.1; done
  _x xdpyinfo >/dev/null 2>&1 || take_die "Xvfb did not start: $(cat "$TAKE_TMP/xvfb.log")"

  # Every pane runs bash with this rc file: a short prompt, no history file, the film's own functions.
  {
    echo '[ -f /etc/bash.bashrc ] && . /etc/bash.bashrc >/dev/null 2>&1'
    echo 'HISTFILE=/dev/null; unset PROMPT_COMMAND; export LANG=C.UTF-8 LC_ALL=C.UTF-8'
    printf 'PS1=%q\n' "$TAKE_PS1"
    printf 'RUN_DIR=%q\n' "$RUN_DIR"
    echo 'cd "$RUN_DIR" 2>/dev/null'
    [ -n "$TAKE_RC" ] && printf '. %q\n' "$TAKE_RC"
    echo 'clear'
  } >"$TAKE_TMP/bashrc"
  {
    printf 'set -g default-command %q\n' "exec bash --rcfile $TAKE_TMP/bashrc -i"
    echo 'set -g default-terminal tmux-256color'
    echo 'set -g escape-time 0'
    echo 'set -g mouse off'
    echo 'set -g history-limit 5000'
    echo 'set -g base-index 0'
    [ -n "$TAKE_TMUX_CONF" ] && printf 'source-file %q\n' "$TAKE_TMUX_CONF"
  } >"$TAKE_TMP/tmux.conf"

  local xrm=() i
  for i in $(seq 0 15); do xrm+=(-xrm "XTerm*color$i: ${TAKE_PALETTE[$i]}"); done
  LANG=C.UTF-8 LC_ALL=C.UTF-8 _x xterm -fa "$TAKE_FONT" -fs "$TAKE_FONT_SIZE" -b "$TAKE_BORDER" -bw 0 +sb -u8 \
    -bg "$TAKE_BG" -fg "$TAKE_FG" -cr "$TAKE_CURSOR" -title take -geometry 80x24+0+0 \
    -xrm 'XTerm*cursorBlink: false' -xrm "XTerm*scaleHeight: $TAKE_SCALE_HEIGHT" -xrm 'XTerm*allowBoldFonts: true' -xrm 'XTerm*boldMode: false' \
    -xrm 'XTerm*internalBorder: '"$TAKE_BORDER" "${xrm[@]}" \
    -e tmux -L "$TAKE_SOCK" -f "$TAKE_TMP/tmux.conf" new-session -s take >"$TAKE_TMP/xterm.log" 2>&1 &
  TAKE_XTERM_PID=$!
  TAKE_WID=$(_x timeout 10 xdotool search --sync --pid "$TAKE_XTERM_PID" 2>/dev/null | head -1)
  [ -n "$TAKE_WID" ] || TAKE_WID=$(_x timeout 5 xdotool search --sync --name '^take$' | head -1)
  [ -n "$TAKE_WID" ] || take_die "xterm window did not appear: $(cat "$TAKE_TMP/xterm.log")"
  _x xdotool windowmove "$TAKE_WID" 0 0 windowsize "$TAKE_WID" "$TAKE_W" "$TAKE_H" windowfocus "$TAKE_WID"
  for _ in $(seq 50); do tm has-session -t take 2>/dev/null && break; sleep 0.1; done
  tm has-session -t take 2>/dev/null || take_die "tmux did not start"
  # Wait until the tmux client has taken the new window size.
  local last="" now
  for _ in $(seq 50); do
    now=$(tm display -p -t take '#{client_width}x#{client_height}' 2>/dev/null)
    [ -n "$now" ] && [ "$now" = "$last" ] && [ "${now%x*}" -gt 100 ] && break
    last=$now; sleep 0.15
  done
  _take_geometry
  TAKE_PANE0=$(tm display -p -t take '#{pane_id}')
  _x xdotool windowfocus "$TAKE_WID" 2>/dev/null
  take_log "display $TAKE_DISPLAY ${TAKE_W}x${TAKE_H}, terminal ${now}, cell ${TAKE_CW}x${TAKE_CH} px"
}

# Pixel geometry. The cell size is xterm's own resize increment (WM_NORMAL_HINTS): xterm draws whole cells and
# leaves the remainder of a resized window blank, so dividing the window by the tmux size overstates the cell
# (1572 / 32 rows gave 49 px for 48 px rows, and the boxes drifted a pixel per row). The division is the fallback.
_take_geometry() {
  local ww wh cols rows inc
  ww=$(_x xwininfo -id "$TAKE_WID" | awk '/Width:/ {print $2}')
  wh=$(_x xwininfo -id "$TAKE_WID" | awk '/Height:/ {print $2}')
  [ "$ww" = "$TAKE_W" ] && [ "$wh" = "$TAKE_H" ] || take_log "note: xterm window is ${ww}x${wh}, screen ${TAKE_W}x${TAKE_H}"
  cols=$(tm display -p -t take '#{client_width}')
  rows=$(tm display -p -t take '#{client_height}')
  TAKE_CW=$(( (ww - 2 * TAKE_BORDER) / cols ))
  TAKE_CH=$(( (wh - 2 * TAKE_BORDER) / rows ))
  inc=$(_x xprop -id "$TAKE_WID" WM_NORMAL_HINTS 2>/dev/null | awk '/resize increment/ {print $5, $7}')
  if [ -n "$inc" ]; then TAKE_CW=${inc% *}; TAKE_CH=${inc#* }; else take_log "note: no xterm size hints; cell size from the window"; fi
  TAKE_X0=$TAKE_BORDER
  TAKE_Y0=$TAKE_BORDER
  TAKE_ROW_OFF=0
  if [ "$(tm show -gv status)" != "off" ] && [ "$(tm show -gv status-position)" = "top" ]; then TAKE_ROW_OFF=1; fi
}

# take_split h|v [percent] [title] -> prints the new pane id. h = side by side, v = stacked.
take_split() {
  local dir=${1:-h} pct=${2:-50} title=${3:-} id
  id=$(tm split-window "-$dir" -l "${pct}%" -t take -P -F '#{pane_id}') || take_die "split failed"
  [ -n "$title" ] && tm select-pane -t "$id" -T "$title"
  sleep 0.3
  echo "$id"
}
take_title() { tm select-pane -t "$1" -T "$2"; }
take_focus() { tm select-pane -t "$1"; }
# Runs a command in a pane without typing it on camera (setup before take_record_start).
take_send() { tm send-keys -t "$1" -l -- "$2"; tm send-keys -t "$1" Enter; }
take_clear() { tm send-keys -t "$1" -l -- 'clear'; tm send-keys -t "$1" Enter; sleep 0.2; tm clear-history -t "$1"; }
take_pause() { sleep "$1"; }

# Pixel box [x y w h] of pane cells: take_cellbox <pane> <col> <row> <ncols> <nrows>
take_cellbox() {
  local pl pt
  read -r pl pt < <(tm display -p -t "$1" '#{pane_left} #{pane_top}')
  echo $(( TAKE_X0 + (pl + $2) * TAKE_CW )) $(( TAKE_Y0 + (pt + TAKE_ROW_OFF + $3) * TAKE_CH )) $(( $4 * TAKE_CW )) $(( $5 * TAKE_CH ))
}

# ---------- recording ----------
take_record_start() {
  [ -n "$TAKE_TMP" ] || take_die "take_start first"
  : >"$TAKE_TMP/events.tsv"
  rm -f "$TAKE_TMP/t0"
  # The demuxer's first packet carries the wallclock (microseconds) when the first frame was grabbed:
  # that is t0, the take's zero. -debug_ts prints it; everything else of -debug_ts is dropped.
  ffmpeg -hide_banner -nostdin -loglevel info -debug_ts -use_wallclock_as_timestamps 1 \
    -f x11grab -framerate "$TAKE_FPS" -video_size "${TAKE_W}x${TAKE_H}" -draw_mouse 0 -i "$TAKE_DISPLAY" \
    -fps_mode cfr -r "$TAKE_FPS" -c:v libx264 -preset ultrafast -crf 6 -pix_fmt yuv420p -g "$TAKE_FPS" \
    -y "$TAKE_TMP/raw.mkv" 2> >(awk -v t0="$TAKE_TMP/t0" '
        /demuxer -> / && !seen { for (i = 1; i <= NF; i++) if ($i ~ /^pkt_pts_time:/) { split($i, a, ":"); print a[2] > t0; close(t0) } seen = 1; next }
        /_time:/ { next }
        { print }' >"$TAKE_TMP/ffmpeg.log") &
  TAKE_FFMPEG_PID=$!
  for _ in $(seq 100); do [ -s "$TAKE_TMP/t0" ] && break; sleep 0.05; done
  [ -s "$TAKE_TMP/t0" ] || take_die "ffmpeg did not start recording: $(tail -5 "$TAKE_TMP/ffmpeg.log")"
  TAKE_T0=$(cat "$TAKE_TMP/t0")
  take_log "recording (t0 = first frame)"
}

# Appends one event: _take_event '<json fields after "t">'. Times are stored as wallclock and made
# relative to t0 when the take stops.
_take_event() { printf '%s\t%s\n' "$EPOCHREALTIME" "$1" >>"$TAKE_TMP/events.tsv"; }
_take_json_str() { local s=$1; s=${s//\\/\\\\}; s=${s//\"/\\\"}; printf '"%s"' "$s"; }

take_record_stop() {
  [ -n "$TAKE_FFMPEG_PID" ] || take_die "not recording"
  sleep 0.5
  kill -INT "$TAKE_FFMPEG_PID"
  wait "$TAKE_FFMPEG_PID" 2>/dev/null
  TAKE_FFMPEG_PID=""
  sleep 0.3
  local stats
  stats=$(tr '\r' '\n' <"$TAKE_TMP/ffmpeg.log" | grep -E '^frame=' | tail -1)
  take_log "capture: $stats"
  local crf=$TAKE_CRF out="$TAKE_OUT/take.mp4" mb
  while :; do
    ffmpeg -hide_banner -nostdin -loglevel error -i "$TAKE_TMP/raw.mkv" -an -c:v libx264 -preset slow -crf "$crf" \
      -pix_fmt yuv420p -r "$TAKE_FPS" -fps_mode cfr -g $((TAKE_FPS * 2)) -movflags +faststart -y "$out" \
      || take_die "encode failed"
    mb=$(( $(stat -c %s "$out") / 1048576 ))
    [ "$mb" -lt "$TAKE_MAX_MB" ] && break
    [ "$crf" -ge 28 ] && take_die "take.mp4 is ${mb} MB even at CRF $crf: record a shorter take"
    crf=$((crf + 3)); take_log "take.mp4 is ${mb} MB; re-encoding at CRF $crf"
  done
  local frames seconds
  frames=$(ffprobe -v error -select_streams v:0 -count_packets -show_entries stream=nb_read_packets -of csv=p=0 "$out")
  seconds=$(awk -v f="$frames" -v r="$TAKE_FPS" 'BEGIN { printf "%.3f", f / r }')
  TAKE_T0="$TAKE_T0" W="$TAKE_W" H="$TAKE_H" SECONDS_="$seconds" node -e '
    const fs = require("fs");
    const t0 = Number(process.env.TAKE_T0);
    const evs = fs.readFileSync(process.argv[1], "utf8").split("\n").filter(Boolean).map((l) => {
      const [abs, rest] = l.split("\t");
      const t = Math.max(0, Math.round((Number(abs) - t0) * 1000) / 1000);
      return JSON.parse(`{"t":${t},${rest}}`);
    }).sort((a, b) => a.t - b.t);
    const out = { take: "take.mp4", width: +process.env.W, height: +process.env.H, seconds: +process.env.SECONDS_, events: evs };
    fs.writeFileSync(process.argv[2], JSON.stringify(out, null, 1) + "\n");
  ' "$TAKE_TMP/events.tsv" "$TAKE_OUT/take.events.json" || take_die "could not write take.events.json"
  take_log "wrote take.mp4 (${seconds} s, ${frames} frames, ${mb} MB, CRF $crf) and take.events.json ($(wc -l <"$TAKE_TMP/events.tsv") events)"
}

# ---------- acting ----------
_take_ms_sleep() { sleep "$(awk -v a="$1" -v b="$2" -v r="$RANDOM" 'BEGIN { printf "%.3f", (a + (b - a) * r / 32767) / 1000 }')"; }

# take_type <pane> "<command>": focus the pane, type at a human pace, log the typed line's box, press Return.
# Only the box is logged, never the text. TAKE_NO_ENTER=1 types without Return.
take_type() {
  local pane=$1 text=$2 cx cy pw box n i
  tm select-pane -t "$pane"
  sleep 0.15
  read -r cx cy pw < <(tm display -p -t "$pane" '#{cursor_x} #{cursor_y} #{pane_width}')
  n=$(( ${#text} + cx )); [ "$n" -gt "$pw" ] && n=$pw
  read -r -a box < <(take_cellbox "$pane" 0 "$cy" "$n" 1)
  local ev
  ev=$(printf '"kind":"key","x":%d,"y":%d,"w":%d,"h":%d' "${box[0]}" "${box[1]}" "${box[2]}" "${box[3]}")
  for ((i = 0; i < ${#text}; i++)); do
    _take_event "$ev"
    _x xdotool type --delay 0 -- "${text:i:1}"
    _take_ms_sleep "$TAKE_TYPE_MIN_MS" "$TAKE_TYPE_MAX_MS"
  done
  _take_ms_sleep 250 450
  if [ -z "${TAKE_NO_ENTER:-}" ]; then _take_event "$ev"; _x xdotool key Return; fi
}

# take_wait_for <pane> <extended regex> [timeout s]: polls the pane's screen (and recent scrollback).
take_wait_for() {
  local pane=$1 re=$2 to=${3:-30} end
  end=$(awk -v n="$EPOCHREALTIME" -v t="$to" 'BEGIN { printf "%.3f", n + t }')
  while :; do
    tm capture-pane -p -J -t "$pane" -S -200 | grep -Eq -- "$re" && return 0
    awk -v n="$EPOCHREALTIME" -v e="$end" 'BEGIN { exit !(n > e) }' && take_die "timed out after ${to}s waiting for /$re/ in pane $pane"
    sleep 0.1
  done
}

# Row (0-based, visible screen) and text extent of the last visible line of <pane> matching <regex>:
# prints "row first_col ncols", or nothing.
_take_find_line() {
  tm capture-pane -p -t "$1" | awk -v re="$2" '
    $0 ~ re { found = 1; r = NR - 1; line = $0 }
    END { if (!found) exit 1; sub(/[ \t]+$/, "", line); m = match(line, /[^ ]/); print r, m - 1, length(line) - (m - 1) }'
}

# On the last visible line of <pane> matching <line regex>, the first text matching <text regex>:
# prints "row first_col ncols text", or nothing.
_take_find_text() {
  tm capture-pane -p -t "$1" | awk -v re="$2" -v tre="$3" '
    $0 ~ re && match($0, tre) { found = 1; r = NR - 1; c = RSTART - 1; n = RLENGTH; txt = substr($0, RSTART, RLENGTH) }
    END { if (!found) exit 1; print r, c, n, txt }'
}

# take_mark <id> [label] [--line <pane> <regex>] [--block <pane> <first regex> <last regex>] [--box x y w h]
#           [--match <pane> <line regex> <text regex>] [--value <pane> <line regex> <text regex>]
# A named moment at the current take time. --line boxes the last visible line matching the regex;
# --block boxes from the last line matching the first regex to the last line after it matching the second;
# --match boxes only the text matching <text regex> on the last line matching <line regex>;
# --value stores that text (for example a log timestamp) as the mark's value, without boxing it.
take_mark() {
  local id=$1; shift
  local label="" box="" value="" r c n h f rows bx by bw bh
  if [ $# -gt 0 ] && [ "${1#--}" = "$1" ]; then label=$1; shift; fi
  local t=$EPOCHREALTIME
  while [ $# -gt 0 ]; do
    case $1 in
      --line)
        f=$(_take_find_line "$2" "$3") || take_die "mark $id: no line matches /$3/ in pane $2"
        read -r r c n <<<"$f"
        box=$(take_cellbox "$2" "$c" "$r" "$n" 1); shift 3 ;;
      --block)
        rows=$(tm capture-pane -p -t "$2" | awk -v a="$3" -v b="$4" '
          { L[NR] = $0 }
          $0 ~ a { s = NR; e = 0 }
          s && $0 ~ b { e = NR }
          END {
            if (!s || !e) exit 1
            w = 0; c = 999
            for (i = s; i <= e; i++) { l = L[i]; sub(/[ \t]+$/, "", l); if (length(l) > w) w = length(l); m = match(l, /[^ ]/); if (m && m - 1 < c) c = m - 1 }
            print s - 1, c, w - c, e - s + 1 }') || take_die "mark $id: no block /$3/../$4/ in pane $2"
        read -r r c n h <<<"$rows"
        box=$(take_cellbox "$2" "$c" "$r" "$n" "$h"); shift 4 ;;
      --box) box="$2 $3 $4 $5"; shift 5 ;;
      --match)
        f=$(_take_find_text "$2" "$3" "$4") || take_die "mark $id: no /$4/ on a line matching /$3/ in pane $2"
        read -r r c n _ <<<"$f"
        box=$(take_cellbox "$2" "$c" "$r" "$n" 1); shift 4 ;;
      --value)
        f=$(_take_find_text "$2" "$3" "$4") || take_die "mark $id: no value /$4/ on a line matching /$3/ in pane $2"
        read -r _ _ _ value <<<"$f"; shift 4 ;;
      *) take_die "mark $id: unknown option $1" ;;
    esac
  done
  local ev
  ev="\"kind\":\"mark\",\"id\":$(_take_json_str "$id")"
  [ -n "$label" ] && ev+=",\"label\":$(_take_json_str "$label")"
  if [ -n "$box" ]; then read -r bx by bw bh <<<"$box"; ev+=",\"box\":[$bx,$by,$bw,$bh]"; fi
  [ -n "$value" ] && ev+=",\"value\":$(_take_json_str "$value")"
  printf '%s\t%s\n' "$t" "$ev" >>"$TAKE_TMP/events.tsv"
  take_log "mark $id${box:+ box [$box]}${value:+ value $value}"
}
