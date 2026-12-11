#!/bin/bash
# Measures how well take.events.json times match take.mp4 frames. No guest needed.
# Records a short take (to a temp dir, never to footage/) that types N single keystrokes about 0.4 s apart,
# then finds the first frame where each keystroke's character appears and prints
#   delta = (that frame's time in the take) - (the event's logged time)
# A perfect clock gives deltas spread over one frame interval (0 to 33 ms at 30 fps) plus the time X and
# xterm need to draw a key (a few ms). Run: bash video/take/sync-check.sh [N]
set -uo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
N=${1:-30}
TAKE_OUT=$(mktemp -d /tmp/take-sync.XXXXXX)
TAKE_TMUX_CONF="$HERE/tmux.conf"
. "$HERE/lib.sh"
take_start
sleep 0.5
take_record_start
sleep 1
read -r cx cy < <(tm display -p -t "$TAKE_PANE0" '#{cursor_x} #{cursor_y}')
for ((i = 0; i < N; i++)); do
  # One cell box per keystroke: the cell the character lands in.
  read -r bx by bw bh < <(take_cellbox "$TAKE_PANE0" $((cx + i)) "$cy" 1 1)
  _take_event "$(printf '"kind":"key","x":%d,"y":%d,"w":%d,"h":%d' "$bx" "$by" "$bw" "$bh")"
  _x xdotool type --delay 0 -- "x"
  _take_ms_sleep 330 480
done
sleep 0.5
take_record_stop
node -e '
const fs = require("fs"), cp = require("child_process");
const dir = process.argv[1];
const ev = JSON.parse(fs.readFileSync(dir + "/take.events.json", "utf8"));
const fps = 30;
const d = [];
for (const k of ev.events.filter((e) => e.kind === "key")) {
  // Mean brightness of the cell of the key, one byte per frame. The cell is bright while the block cursor sits in
  // it (from the key before) and drops when this key lands and the cursor moves on: that drop is the key.
  const v = cp.execFileSync("ffmpeg", ["-v", "error", "-i", dir + "/take.mp4", "-vf", `crop=${k.w}:${k.h}:${k.x}:${k.y},format=gray,scale=1:1:flags=area`, "-f", "rawvideo", "-"], { maxBuffer: 1e8 });
  const hi = Math.max(...v);
  const thr = (hi + v[v.length - 1]) / 2;
  let f = -1;
  for (let i = 1; i < v.length; i++) if (v[i - 1] > thr && v[i] <= thr) f = i;
  if (f > 0) d.push(f / fps - k.t);
}
d.sort((a, b) => a - b);
const ms = (x) => Math.round(x * 1000);
const mean = d.reduce((a, b) => a + b, 0) / d.length;
console.log(`sync-check: ${d.length} keystrokes; frame time minus event time (ms): min ${ms(d[0])}, median ${ms(d[d.length >> 1])}, mean ${ms(mean)}, max ${ms(d[d.length - 1])}`);
console.log(`  all: ${d.map(ms).join(" ")}`);
' "$TAKE_OUT"
rm -rf "$TAKE_OUT"
