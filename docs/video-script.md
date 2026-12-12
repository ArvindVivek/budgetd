# Video script: shot list ("Three attacks", under 3 minutes)

The words are in [voiceover-script.md](voiceover-script.md); this file says what is on screen while each
paragraph is read. The direction is `qnx-hackathon` doc 15, section 2.

The spine of the film is one continuous screen recording, `video/footage/take.mp4` (156 s): three shells on
the QNX 8.0 guest in a tmux window, typed by `video/take/demo.sh`. Pane A, across the top, runs the control
loop; pane B, lower left, is the operator; pane C, lower right, prints how many of the neighbour's threads are
busy and at which priority, from `pidin`, four times a second. `video/footage/EDL.json` says which stretch of
the take each paragraph shows; waits play faster with a speed badge, typing and results at real speed. Every
number over the take is read from the take at a mark (`video/footage/take.events.json`); numbers from
`evidence/` appear only in the graphic paragraphs 5 and 9. Cuts land on a tick of the control task, hard.

The take's own counts are kept on a three-row scoreboard (neighbour, guard killed, server flood; without and
with Budgetd's answer) that fills as the rounds end and returns, enlarged, in paragraph 10.

| # | Paragraph | Type | Take stretch | Screen |
|---|-----------|------|--------------|--------|
| 1 | The control task | graphic | | A strip of 10 ms windows with the control task's ticks landing on time; an amber block (the vision package) grows across the windows and the ticks turn late and red. |
| 2 | Attack one: a neighbour | take | `base-start` to `r1-done+2` | Disclosure chip. `loop -s 5`: zoom on "0 missed". `loop -s 10`, then `cat hog8.hog` and `hog -p 31 hog8.hog &`; pane C reads "8 threads at priority 30f", callout "eight threads at 30". `slay hog`: the loop's line, "572 missed the deadline", zoomed with a red sweep; a timer shows the loop's real seconds. Scoreboard row 1 opens. |
| 3 | The cap | take | `r1-done+2` to `r1b-done+3` | `budgetd &`, then `budget create hungry -w 10ms -b 2ms`, zoomed, callout "2 ms in every 10". `budget run`: pane C turns to priority 5, callout "lowered to 5". A small diagram: read its clock, lower to 5, new window back to 30. `loop -s 10` ends "0 missed the deadline", green sweep. Scoreboard row 1 completes. |
| 4 | The window, slowed down | take | `r1b-done+3` to `flip12+0.3` | The status read: `bg_prio=5`, `demotions=21260`, callout "lowered, not stopped". `budget delete hungry`, then `budget create hungry -w 1s -b 500ms`, callout "window stretched to 1 s". The camera moves into pane C and holds six seconds of real time while it flips between 30f and 5f twelve times; a strip beside it marks each flip. |
| 5 | What QNX provides | graphic | | The capped program, its processor clock and Budgetd, with three labelled arrows: another process's clock, priority set from outside, start and end events. A timeline: the kernel timer 2.58 ms late, against reading the clock on every 1 ms tick. |
| 6 | Attack two: the guard is killed | take | `flip12+0.3` to `no-group+3` | `slay -f -s SIGKILL budgetd`, typed while pane C reads 5f: pane C stays at 5f, callout "stuck at background priority". `budgetd &`: pane C returns to 30f, callout "journal restores them". `ls /dev/budget` lists `ctl events` only, callout "group must be recreated". Scoreboard row 2. |
| 7 | Attack three: a flood | take | `no-group+3` to `r2-done+2` | `srv budsrv &`, then `cat flood.hog` (two threads that send to the server forever), callout "work sent to a server". Both groups created, the server joined, the flood run; `loop -s 5` ends "395 missed the deadline", red sweep. Scoreboard row 3 opens. |
| 8 | The senders, lowered | take | `r2-done+2` to `r2b-done+3` | `budget create shared -w 10ms -b 500us --demote-senders`, the flag swept, callout "lower the senders too". The flood again; `loop -s 5` ends "0 missed the deadline", green sweep. Scoreboard row 3 completes. |
| 9 | The full runs | graphic | | From `evidence/final/`: 60,000 releases, 0 missed, longest start delay 1.39 ms; then 1.4 % of one processor and 20 attack programs, 0 breaches. Disclosure chip. |
| 10 | Three attacks | graphic | | The scoreboard from the take, enlarged, then the end card: category, Apache-2.0, repository address, QNX logo. |
