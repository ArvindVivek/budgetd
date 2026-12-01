# Handoff: where the QNX phase ends (2026-12-01)

For the coordinator. Everything below was verified by running it unless it says
"inferred". All timing numbers are **development numbers**: the PC was shared
with other guests and work. What is left for the coordinator is the quiet-machine
run (section 3) and the submission steps that are the owner's.

## 0. State in one paragraph

Gate: `make test` gives 159/159 C test cases (12 607 checks) plain and under
ASan/UBSan, 122 Python tests, 10 scripts through `sh -n`; `make check-qnx`
parses 19 files; `make qnx` builds with `-Werror`. Branch `main`, last commit
at the time of writing in `git log`. The guest is stopped. The rehearsal of
`scripts/host/quiet_run.sh` (120 s for S0 and S2 instead of 600 s) ran end to
end with `ALLOW_BUSY=1` and left `evidence/dev-2026-11-30b/` (14 MB), chart data
in `media/dev-2026-11-30b/`, and the five demo clips in `video/clips/`.

## 1. Result per item of the brief

| # | Item | Status | Evidence |
|---|------|--------|----------|
| 1 | Gate green | done | counts above |
| 2 | S4 had no escape events | **done.** The first S4 made 50 threads at priority 40 once; the window cycle lowers and restores those and none escapes. Now 50 threads each spin 1 ms and `setprio 40`: 14 622 escapes caught in 60 s in the last pass (28 216 in the first), 0 misses in 6000 releases, longest start delay 8.2 ms | `scripts/qnx/run_scenario.sh` (S4), `evidence/dev-2026-11-30b/S4/` |
| 3 | S9 at 4 and 16 groups | **done.** Admission passes at 2 ms in 100 ms. budgetd's CPU: 0.73%, 1.35%, 2.91% of one CPU for 1, 4, 16 groups (before the cost work: 2.19, 3.87, 9.58%). The loop beside 4 and 16 groups misses (590 and 418 of 6000): the registered bound for that many groups is above T, so this is the model's own prediction (design 11), not a finding | `S9/`, `s9_before_cost/` |
| 4 | Attack programs on the guest | **done, one open residue** (below). 2 regression programs and the 10 model programs: 0 against the rule. 10 random programs: 9 clean, `random-03` makes 31% of releases late (design 5.3.4) | `attacks.csv`, `model.csv`, `random.csv`, `summary.md` |
| 5 | m08, m04, m10 | **done.** m08 (five senders) and `001-late-sender`: 0 misses over 60 s. m04 (250 threads) and m10 (200): the first guest run starved the loop for 55 s (5813 of 6000 late); root cause and fix in design 11; now 0 of 6000 for both, max reaction 640 and 1216 us, above R_cap = 0.5 ms (logged as `breach` events, the leak L2). W3 done: the simulator's reaction defaults are now 30 us + 3 us per thread (`host/sim/scenarios.c`), measured 36 us for 2 threads, 804 us for 252 | `evidence/day1/m04_diagnosis.txt`, design 11 |
| 6 | Overhead estimate and per-tick cost | **done.** Design text corrected (5.3.3, 11): measured 2.2%, not 0.3%. Probe D7 split the tick; a periodic wake timer and kept `/proc` descriptors cut it to 0.97 to 1.40% (old 2.54 to 3.51%) for one group | `evidence/day1/p7_tickcost.txt`, `cost_ab.txt` |
| 7 | Sporadic mode gone | **done.** `grep -i sporadic` over README, docs, scripts, code finds only history and the probe: design 4 keeps the probe-D6 table (8 threads at 250 us each took 73%), `docs/day1-probes.md` D6, `docs/research.md` and `docs/codelab-outline.md` (what QNX 8.0 offers), `target/include/budget.h` (a comment). No option, help text or script offers it | |
| 8 | README, form, runbook, build plan | **done.** QEMU/KVM, the registered mechanism and what replaced it (S2T: first pass 7 misses in 12 000, longest 9.75 ms; this pass 14 in 12 000, 9.22 ms), r29 (B + 1.5 ms), void numbers removed. The README and form results blocks are written by `scripts/host/fill_results.py` from `evidence/` | |
| 9 | Voice-over script | **done**, 416 words, scene-timed, numbers from `evidence/` with a source table | `docs/voiceover-script.md`, `docs/video-script.md` |
| 10 | Clips and chart data | **done** | `video/clips/{hog,cap,restore,status,flood}.cast` + `.txt`; `media/dev-2026-11-30b/*-per-second.csv` |
| 11 | This file, push, Windows clone, guest | see the end of the file | |

## 2. Things the pass found, in the order it found them

Each has a commit, a test where a test can show it, and its evidence.

1. **Tick phase** (design 5.3.2, probes D8 and D9). The kernel's tick edge
   falls within tens of microseconds of a multiple of 1 ms in
   `CLOCK_MONOTONIC`, and a request "at the next tick" was served a tick late.
   On one boot budgetd polled every second tick (S2 overshoot median 1.82 ms
   against 0.85 ms after the fix) and the canary saw every wake as late. Fixed
   in the QNX layer (a POLL or RESCAN entry is served at the nearest tick
   pulse; periodic wake timer) and in the canary (it sleeps half a tick after
   its last wake). On the boot used for the archived A/B the change made no
   difference (p50 0.96 against 0.92 ms; `nearest_tick_ab/`), so the 1.82 to
   0.85 ms result is in a commit message and the design text, not archived.
2. **Disk of the guest** is 64 MB, and qnx6 returns deleted blocks only at a
   `sync`. A 10-minute run does not fit unpacked, an `io-sock` core file of 55 MB
   once filled it, and `qnx-guest.sh stop` (kills QEMU 2 s after asking) left an
   image that did not mount once and had to be rebuilt with
   `qnx-guest.sh build budgetd`. Now: every scenario and attack is gzipped when
   it ends, `need_space` checks before each, `quiet_run.sh` clears the guest and
   syncs before stopping it, `guest.sh deploy` refuses when under 20 MB are free,
   and `host.txt` records core files on the guest. **Two crashes of `io-sock`**
   (core files, ssh unreachable, one vCPU at 100%) happened during heavy attack
   runs; the cause is not known and they did not recur in the final pass
   (`host.txt`: core files 0).
3. **m04/m10**: restore was O(N^2) (above, design 11).
4. **Server priority** (design 5.3.4): lowering the server before its senders
   left it at current priority 30. Senders are now lowered first
   (`senders/senders_are_lowered_before_the_server`). The server's saved priority
   no longer is the boosted one, because a thread already at the background
   priority is not saved.
5. **procfs tail** (probe D11): 4.4% of procfs requests took over 1 ms, worst
   30 ms; `SchedSet` and clock reads never did. Restore reads no `/proc`
   (`thread_info` = `SchedGet`).
6. **Random generator** wrote about 1 in 100 programs that `hogcheck` refused;
   fixed without changing the stream of the others.
7. **Report**: late releases are split into canary late, budgetd's own window
   events late (more than one tick plus R_cap, or `stalled=1`) and attributable
   to the capped group; S9 CPU share is read; `.gz` files are read.

## 3. The quiet-machine run, for the coordinator

    scripts/host/quiet_run.sh                  # about 80 minutes, everything else stopped
    python3 -m host.report.qnxrun evidence/final     # already done by quiet_run
    python3 scripts/host/fill_results.py evidence/final
    # then change the spoken numbers in docs/voiceover-script.md to match evidence/final/summary.md
    scripts/host/record_clips.sh $(cat evidence/final/S0/j0_ns)   # optional: clips on the quiet boot

`quiet_run.sh` stops other work only by refusing to start while another guest
runs; it also checks 5 s of the canary after boot (4950 wakes of 5000, at most 5
slept-through ticks, worst 3 ms) and stops if the guest is not running steadily.
Pinning to host CPUs 20 and 22 was rehearsed (`host.txt`); its effect on the
numbers was not measured separately on the shared PC.

What to expect and what is already known:

- **S2** passed in every rehearsal pass once the tick-phase fix was in, so the
  coordinator's run can be read against the rule from S0's J0: J0 up to 2 ms
  promises no miss (0.5 ms for the escape claim). On the shared PC J0 was 2.85
  to 5.5 ms, so the registered no-miss claim did not apply and S2 still had 0
  misses.
- **S2T** (the first mechanism) had 7, 2, 10 and 14 misses in 12 000 in the four
  full passes (longest start delay 9.1 to 10.3 ms against a rule of J0 + 7 ms);
  the three that were judged against their rule at a large J0 failed it by
  misses, not by delay. That is the finding, not a defect (D4).
- **S9** at 4 and 16 groups misses by design.
- **S11 (a) and (b)** fail by design; **(c)** passed 0 of 12 000 in every pass.
- **`random-03`** is the open one (below). The quiet run shows whether it still
  fails with no other guest on the PC.
- The overshoot at exhaustion (design 5.3.2) is 0.92 ms typically and up to 2.7
  ms in a few windows, so the registered 1.5 ms is exceeded there; the loop was
  not late because of it. The quiet run will say whether that is the shared PC.

## 4. Not fixed, stated exactly

1. **`random-03`, and `send srv 100 24ms` from two threads** (design 5.3.4).
   Under S11 arm (c) a program whose threads send messages that take the
   server 16 to 28 ms each still makes 0.3 to 12% of the loop's releases late
   (random-03: 1887 of 6000, longest 24.2 ms, canary on time), up to one
   message length. Tried and ruled out, each with its result in design 5.3.4:
   budgetd stalls (trace: no call over 0.4 ms), server stickiness (SchedGet log
   all 5/5 after the reorder), syscall-spin kernel-lock contention (a server
   spinning in user mode was no better), procfs tail (removed from the restore
   path). Not tried: a priority-63 watcher that does not use procfs (the watcher
   I wrote delays the loop itself), and moving the server to the loop's CPU.
   Suggested next step: a watcher thread inside `srv` that logs its own
   priority and CPU every 250 us without procfs.
2. The two `io-sock` crashes (above).
3. Overshoot at exhaustion above 1.5 ms in about 1 window in 5 on one boot
   (design 5.3.2): cause of the extra tick not found.

None of these is hidden in the README: it names `random-03` and points at
design 5.3.4.

## 5. Decisions made (technical, per CLAUDE.md)

- S4 reworked to `setprio` escapes rather than a bounded spawn loop, because the
  hog language rejects `spawn` inside `repeat forever` and 256 threads would
  not last 60 s.
- Wake timer periodic while the next wakeup is the next tick; one `/proc`
  descriptor per member, dropped on any failure.
- A POLL/RESCAN entry is due within half a tick of a pulse; WINDOW stays strict.
- Canary: sleeps half a tick after its last wake; lateness = gap beyond one tick.
- The restore no longer reads `/proc`; identity comes from the member list.
  Replay at start still reads it (it has no member list).
- Senders are lowered before the server.
- Evidence files over 100 KB are gzipped on the guest; reports read `.gz`.
- "budgetd's own events late" means a window event later than one tick plus
  R_cap or marked stalled: a tick-late window is normal on some boots.
- The attack judges still count any miss as a breach (no excuse for a boot whose
  J0 is too large); `summary.md` shows the attribution next to it.
- Probe numbering: D7 tick cost, D8 tick phase, D9 CPU-clock freshness, D10
  watcher (diagnostic), D11 procfs latency. (An `inherit` probe was dropped; its
  question is answered by hand in `evidence/day1/inherit_follow.txt`. The
  D11 output file prints "D12" because the probe was renamed after its first
  runs.)
- `docs/video-script.md` is the shot list; `docs/voiceover-script.md` the words.

## 6. Setup facts for the next session

- Work in WSL Ubuntu, `/home/arvind/qnx/budgetd`. Run WSL commands as
  `wsl -d Ubuntu -u root -- su - arvind -c "..."`; write scripts to
  `/home/arvind/scratch/budgetd/` instead of fighting quotes. In Git Bash a
  heredoc eats one level of backslashes: use the Write/Edit tools for anything
  with `\n` in C or Python.
- Files edited over `\\wsl.localhost\...` become root-owned; `scratch/budgetd/run.sh`
  chowns before running a script. An edit made through `sed -i` as root drops the
  executable bit of a script: `chmod +x scripts/host/*.sh scripts/qnx/*.sh`.
- `~/bin/qnx-guest.sh status|start|stop`; the guest is ssh port 2302.
  **Sync before a stop** (`scripts/host/guest.sh ssh 'sync; sleep 3; sync'`).
- `scripts/qnx/diag_send.sh PROGRAM.hog` runs one attack with a watcher on the
  server; `NOWATCH=1` runs it without (the watcher distorts the loop).
- `scripts/qnx/cost.sh` compares the CPU use of two builds (`BUDGETD_BIN=`).
- Never commit SDK files, images, or keys; none are in the tree.
