# Video script: shot list (under 3 minutes)

The words are in [voiceover-script.md](voiceover-script.md); this file says
what is on screen while each paragraph is read, and which file holds the
picture. Keep the two in step: the scene names and times below are the ones
in the voiceover script.

The domain is a robot arm on a packaging line and a vision package that takes
every cycle, drawn as a plain schematic: a control task's cycle counter and a
neighbour's CPU bar. Screen recordings come from the QNX guest
(`video/clips/*.cast`, asciinema v2, with the plain text in `*.txt`); the
numbers on screen come from `evidence/`, never from a clip. The clips are
development runs on a shared PC and show behaviour, not the bound.

| Scene | Time | Screen | Source |
|-------|------|--------|--------|
| 1. The problem | 0:00 to 0:35 | A schematic of the arm's control task (a 10 ms cycle counter) beside a vision package; then the package's CPU bar rising until the loop's "late" counter climbs. Caption: "someone else's program, no source, no opt-in" | `video/clips/hog.cast` (the uncapped run), `evidence/*/S1/` |
| 2. Live on QNX | 0:35 to 1:15 | The terminal on the guest: `budget create hungry -w 10ms -b 2ms`, `budget run -g hungry -- hog ...`, the loop beside it staying at zero late; then `cat /dev/budget/hungry` | `video/clips/cap.cast`, `video/clips/status.cast` |
| 3. The result | 1:15 to 2:00 | Split screen: the IPC flood arms (a) and (b) failing, (c) holding; then budgetd killed with SIGKILL while a group is lowered, threads stuck at priority 5, budgetd restarted, threads back | `video/clips/flood.cast`, `video/clips/restore.cast`, `evidence/*/S11a`, `S11b`, `S11c`, `S8` |
| 4. What is QNX-specific | 2:00 to 2:25 | Architecture diagram: CPU-time clocks of other processes, `SchedSet`, procfs thread status, process events, abilities, resmgr at `/dev/budget`. A short bar chart: eight threads under `SCHED_SPORADIC`, 73% of a CPU against a 20% target | design 8, `evidence/day1/p6_sporadic.txt` |
| 5. The measured numbers | 2:25 to 2:49 (end card to 2:55) | One table, large type: the misses and longest delay with and without the cap (2909 of 3000 and 0 of 60 000), budgetd's own CPU use (1.40% for one group, 4.75% for sixteen), the 10 + 10 attack programs judged, the first mechanism's 13 misses in 12 000 | `evidence/*/summary.md`, `media/` chart CSVs |

Chart data for the animation: `media/*/<run>-per-second.csv` (releases,
misses, worst and p99 start delay and the canary's worst lateness for each
second of a run).
