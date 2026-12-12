# The demo take

The film's six take scenes show one real screen recording: three shells on the QNX 8.0 guest in a tmux window
on an X display inside WSL, typed by `demo.sh`, with the control loop, the busy neighbour, Budgetd and the
shared server all running on the guest. The script also writes a log of what happened when (keystrokes, marks,
values read off the screen), so the film can zoom, box and caption exact lines, move the window strip in step
with pane C and fill the scoreboard with the take's own miss counts.

Takes are recorded on the Windows PC that runs the QNX guest. The Mac only renders: it needs
`footage/take.mp4`, `footage/take.events.json` and `footage/EDL.json`, all committed in this repo.

## Recording

Needs, in WSL (Ubuntu): `Xvfb xterm tmux xdotool x11-utils ffmpeg node` and the Roboto Mono font (in
`~/.fonts` is enough), plus the guest with the programs deployed.

    GUEST_CPUS=4 ~/bin/qnx-guest.sh start budgetd 2302
    (cd ~/qnx/budgetd && make qnx && scripts/host/guest.sh deploy)
    TAKE_OUT=/tmp/rehearsal bash "/mnt/c/.../budgetd/video/take/demo.sh"   # a rehearsal: same steps, elsewhere
    bash "/mnt/c/.../budgetd/video/take/demo.sh"                           # writes video/footage/take.mp4 + take.events.json
    ~/bin/qnx-guest.sh stop budgetd

`demo.sh` is the film's script (doc 15, section 2.2, steps 1 to 15). It sources `lib.sh` (the recorder shared
by the five films: Xvfb `:78` at 2880x1620, a full-screen xterm, tmux with `tmux.conf`, typing at 45 to 80 ms
a key, marks, ffmpeg x11grab at 30 fps, x264 raised in CRF steps until the file is under 60 MB) and `rc.sh`
(the `guest` and `guest_shell` helpers that reach the guest over SSH on port 2302). If a step fails the
script stops, keeps a screenshot and the pane texts in its temp folder, and the whole take is recorded again;
the file is never spliced or trimmed. No step calls a model.

`sync-check.sh` measures how closely event times match the picture (no guest needed).

## MANIFEST

What the take shows, pane by pane. Everything on screen is typed or printed by a real program on the guest.

- **Pane A, "CONTROL LOOP"** (top, full width, 128 columns, 10 rows): `loop -s 5` and `loop -s 10`, the
  control task (one job every 10 ms at priority 20 on CPU 1). It prints its result line when it ends.
- **Pane B, "OPERATOR"** (bottom left, 72 columns): every other typed command: the attack files, `hog`,
  `budgetd &`, `budget create/run/delete/join`, the status read, the kill, `srv`.
- **Pane C, "NEIGHBOUR'S BUSY THREADS: PRIORITY NOW (PIDIN)"** (bottom right, 55 columns): started before
  frame 0, off camera:

      while :; do pidin | awk '$3 ~ /hog$/ && $5 ~ /READY|RUNNING/ {n[$4]++} END {s = ""; for (p in n) s = s sprintf("%d thread%s at priority %s  ", n[p], n[p] == 1 ? "" : "s", p); if (s == "") s = "no busy threads"; printf "\r%-54s", s}'; sleep 0.25; done

  It rewrites one line in place every 0.25 s plus the time `pidin` takes.

Before frame 0, off camera: no `budgetd`, `hog`, `srv` or `loop` runs, no journal in `/dev/shmem`,
`sysctl -w net.inet.tcp.per_cpu_timers=0`, and `/tmp/take` holds the two attack files:

    hog8.hog:   spawn 8 prio 30 { repeat forever { spin 10ms } }
    flood.hog:  thread { send budsrv forever 2ms }
                send budsrv forever 2ms

## Guest files

`demo.sh` checks for `budgetd`, `budget`, `loop`, `hog` and `srv` in `/tmp/budgetd/bin` on the guest
(`scripts/host/guest.sh deploy` puts them there) and stops with the command to run if one is missing.

## Marks

`base-start`, `base-cmd`, `base-done` (value: the misses); `r1-loop`, `hog-file`, `hog-start`, `hog-prio`,
`hog-stop`, `r1-done` (value), `r1-line`; `cap-create`, `cap-run`, `r1b-loop`, `r1b-done` (value), `r1b-line`;
`status`, `status-prio`, `status-dem`; `deleted`, `slow-create`, `slow-run`, `slow-flip` (box: pane C, value:
the priority), `flip1`, `flip2` ... (every change of pane C's priority until the kill, value `30f` or `5f`);
`kill9`, `stuck` (value), `stuck-end`, `restored` (value); `no-group`; `flood-file`, `flood-run`, `r2-loop`,
`flood-stop`, `r2-done` (value), `r2-line`; `senders`, `flood-run2`, `r2b-loop`, `r2b-done` (value),
`r2b-line`; `end`.

## footage/EDL.json

Which stretch of the take each scene shows. `from` and `to` are seconds, mark ids, or `"mark+N"` / `"mark-N"`
offsets in seconds. Paragraph stretches are contiguous, so nothing of the take is skipped between scenes.
`scripts/take.mjs` fits each scene's stretches to the scene's length (action 0.9 to 1.15x, waits up to 12x
with a speed badge, at most 1.5 s held on the last frame) and stops the build if one cannot fit.

## Decisions

Where the take differs from doc 15, section 2.2, and why.

- **Four guest vCPUs** (`GUEST_CPUS=4`), as in the evidence runs: `loop` and `hog` pin to CPU 1 and the shells
  stay responsive on the others.
- **Pane A on top, full width; B and C below.** Doc 15 puts A at the left in 62 columns, but the loop's
  result line is about 100 characters and would wrap.
- **Roboto Mono at 27 px, line height 1.0, 128 by 32 cells of 22 by 49 px.** At 30 px with the line height cut
  to 0.9 (118 by 32 cells) the descenders of p and y overhung the row below, and pane C's rewrites and pane
  A's scrolling left fragments of them on screen. At line height 1.0 every glyph fits its cell.
- **Pane C counts only busy threads (READY or RUNNING) and rewrites its line in place.** Doc 15's counter
  counts every thread of `hog`, so its sleeping watchdog thread (priority 63) and its main thread waiting for
  the others (31) would sit in the line next to the eight spinning ones.
- **`hog8.hog` is `spawn 8 prio 30`, run as `hog -p 31`** (doc 15: `spawn 8 inherit`, `hog hog8.hog`). With
  `inherit`, the main thread spawns its first FIFO spinner at its own priority on CPU 1 and then waits READY
  behind it: one thread starts, not eight, and `slay hog` cannot end it (probe D5 in `docs/day1-probes.md`).
  With the main thread one step above its workers all eight start, and `slay hog` ends them.
- **The status read shows two keys, `bg_prio` and `demotions`** (doc 15: five). `state` alternates within
  every 10 ms window (`poll` while the allowance lasts, `demoted` after it), so a single reading says nothing
  about the program; `budget_us` and `escapes` repeat the command typed above and a zero.
- **The kill is timed by pane C**, not by `state=demoted`: Enter goes in 0.15 s after pane C turns to `5f`.
- **The shell prompt comes 0.3 s after each command returns** (`PS1='$(sleep 0.3)qnx# '` in `rc.sh`), so the
  start line a background program prints (`hog: pid ... running`) lands above the next prompt instead of
  after it.
- **Pane B is 72 columns wide** so the shell's job report (`[1] + Done (143)  budget run ...`, about 70
  characters) stays on one line.
- **Both `budget delete` and the loop stopped by hand worked as typed**; doc 15's fallbacks (section 8) were
  not needed.
- **Every loop starts before the attack it measures.** A loop started while the eight threads already spin
  cannot run at all on CPU 1: in a probe on this guest, `loop -s 3` started one second after `hog`, printed
  its start line only when `hog` was slain five seconds later, and then reported 300 jobs and 0 missed,
  because it times its jobs from its own first one. A loop started first is the honest measure.

## The recorded take

156.1 s, 4682 frames at 30 fps, 19 MB (CRF 16). Values read at the marks: base 0, `r1-done` 572 of 1000
missed, `r1b-done` 0 of 1000, `r2-done` 395 of 500, `r2b-done` 0 of 500; `demotions=21260` at `status`.
Twelve priority changes of pane C between `slow-flip` and `kill9` (73.7 s to 79.6 s), each 0.3 to 0.6 s
apart. The counts differ a little from take to take on this virtual machine (rehearsals: 596 to 610 and
280 to 490 missed with the neighbour unchecked, 0 with the cap).
