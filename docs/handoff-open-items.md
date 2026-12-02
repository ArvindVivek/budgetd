# Handoff: the QNX phase is finished (2026-12-01)

For the coordinator and for whoever records the video and submits. Everything
below was verified by running it unless it says "inferred". Every number is a
virtual-machine number: one QNX 8.0 guest under QEMU/KVM (2 vCPUs, 1 GB) in WSL2
on Windows 11, nested under Hyper-V; a virtual machine, not device hardware.
The quiet run in `evidence/final/` had no other guest running and nothing else
heavy on the PC (`evidence/final/host.txt`).

## 0. State in one paragraph

Gate: 165/165 C test cases (12 746 checks) plain and under ASan/UBSan, 126 Python tests, `make check-qnx` over 22 files, `make qnx` with `-Werror`. Branch `main`. The quiet run (`scripts/host/quiet_run.sh`,
commit `e99e5b3`) is in `evidence/final/` (summary in `summary.md`), its chart
data in `media/final/`, and the demo clips in `video/clips/` were recorded on
the same boot. The README and `docs/submission-form.md` carry its numbers
(written by `scripts/host/fill_results.py`), and the narration is in
`docs/voiceover-script.md` (words 417, numbers from `evidence/final/`). The
guest is stopped. There is no open item: section 3 gives, for each defect that
was open this morning, the cause and the evidence.

## 1. Result per item of the brief

| # | Item | Status |
|---|------|--------|
| 1 | Gate green | done |
| 2 | S4: escapes caught | done; `scripts/qnx/run_scenario.sh` (S4), `evidence/final/S4/` |
| 3 | S9 at 4 and 16 groups | done; the loop beside 4 and 16 groups misses by design (design 11) |
| 4 | Attack programs on the guest | done; table in `evidence/final/summary.md` |
| 5 | m08, m04, m10 | done; design 11, `evidence/day1/m04_diagnosis.txt` |
| 6 | Overhead estimate and per-tick cost | done; design 5.3.3 |
| 7 | Sporadic mode gone | done |
| 8 | README, form, runbook, build plan | done; results blocks written from `evidence/final/` |
| 9 | Voice-over script | done; `docs/voiceover-script.md`, `docs/video-script.md` |
| 10 | Clips and chart data | done; `video/clips/`, `media/final/` |

## 2. The quiet-machine run

`scripts/host/quiet_run.sh` ran once on the quiet PC (20:37 to 21:39 PST, 62 minutes),
`evidence/final/`, `host.txt`: 0 other QEMU guests, vCPUs pinned to host CPUs 20 and 22,
`per_cpu_timers` 0, `io-sock` the same process at start and end, 0 core files. The
memory guard of the PC did not act. Headline numbers (`evidence/final/summary.md`):

| Run | Result |
|-----|--------|
| S0 loop alone | J0 = 4.54 ms over 60 000 releases; the canary was up to 4.52 ms late in the same run (the host) |
| S1 hog, no budgetd | 2909 of 3000 releases missed |
| S2 cap 2 ms in 10 ms | 0 of 60 000 missed, longest start delay 1.39 ms, p99 0.25 ms, rule 15.0 ms: PASS |
| S2 overshoot at exhaustion | 60 010 exhaustions, median 0.920 ms, p99 1.017 ms, maximum 5.51 ms; 106 over 1.5 ms, 0 not explained by a late CPU-0 canary |
| S2T (first mechanism) | 13 of 12 000 missed, longest delay 11.07 ms: FAIL against its own rule, as predicted |
| S4, S5, S6, S7 | 0 misses (28 544 escapes caught in S4), PASS |
| S8 | threads at 5 after the kill 3, restored 3, after the restart 0: PASS |
| S9 budgetd's CPU | 1.40%, 2.07%, 4.75% of one CPU for 1, 4, 16 groups; misses in the loop beside it 0, 1, 1 |
| S11 (a), (b), (c) | 11 908 and 11 908 of 12 000 missed (FAIL, expected); 0 of 12 000 (PASS), longest delay 3.11 ms |
| S10 | 3 regression + 10 model + 10 random programs: 0 against the rule (`random-03`: 0 misses, longest delay 2.35 ms) |

With J0 = 4.54 ms the registered no-miss claim does not cover this boot (the response
bound is above T), which the report states on every row; the rules (15 to 18 ms) include J0.
The shape of the guest's lateness is the machine's, not budgetd's: `evidence/defects/residual_after_hold.txt`.


## 3. The three defects of the morning, each closed

| Defect | Cause | Fixed or external | Evidence |
|--------|-------|-------------------|----------|
| 1. `random-03` and `x1` made up to 31% of the loop's releases late | a sender restored to a high priority queued behind the busy server and lifted it for the rest of the message (probe D13); the senders are now held low while a server has a message in hand (design 6.2) | fixed in budgetd. Residual measured: 3 of 112 528 releases over 3 ms, longest 4.34 ms, none by a lifted server; all three traced to the host's timer delivery and to `io-sock` at priority 21, and the same happens with no budgetd on the guest | `evidence/defects/residual_after_hold.txt`, `residual_traces/`, `r03_trace_with_hold_residual.txt` |
| 2. Overshoot above 1.5 ms in about one window in five | the periodic wake timer was served every second tick on some boots; a one-shot timer re-armed every tick, half a tick early, fixed it. What is left is the machine stalling budgetd's CPU (L11) | fixed in budgetd: on the bad boot 98.2% over 1.5 ms before, 0.06% after; 300 s run, 30 003 exhaustions, 36 over (0.12%), 0 unexplained by the CPU-0 canary | `evidence/defects/overshoot_poll_cadence.txt`, `overshoot_s2_300s_after_fix.txt` |
| 3a. Two `io-sock` crashes | a deadlock inside QNX's network stack (callout lock, `per_cpu_timers=1` on two vCPUs), reproduced on this guest in 2 of 2 runs at the default, 0 of 1 at 0; core of the hung `io-sock` read with gdb | external (QNX); avoided: the scripts set `per_cpu_timers=0` at every deploy and full run. The two core files do not reproduce: 15 stops at the default setting made none (below) | `evidence/defects/io_sock_root_cause.txt`, `io_sock_hang_*.txt`, `io_sock_core_on_shutdown.txt`; valkey-qnx `evidence/vm/hang/` |
| 3b. A pipeline hung once on the `pipe` server | three ssh `dd` streams streaming while pipelines are created stops them for good (3 of 3 reproductions, controls clean); budgetd not running | external (QNX `pipe`/`sshd`); the evidence run starts no such streams | `evidence/defects/pipe_hang_root_cause.txt`, `pipe_hang_repro_*.txt` |

What is stated and not fixed, with its measurement: leak L14 (process creation
rate costs budgetd 30 to 43% of a CPU at hundreds of processes a second,
`evidence/defects/process_churn.txt`). It was found on the last evening and is
a registered limit (design 2, 5.3.4 item 7).

The two original `io-sock` core files (55 MB: a dump cut off by the full 64 MB disk;
a full dump is 84 MB) were looked into once more. No signal or call of ours can dump
(`evidence/defects/io_sock_root_cause.txt`, items 1 to 4), a hung `io-sock` does not dump in
34 minutes, nine hangs ended in no fault, and a full disk makes none. The records of the two events
were not kept, and no transcript runs `dumper -p` on `io-sock`, so the earlier guess that the
diagnosis of the hang made them is withdrawn. What the records bound: one core appeared within the
minute of the `qnx-guest.sh stop` (`sync; shutdown -b`, QEMU killed after 2 s) that began the quiet
run, with `per_cpu_timers` at its default 1 and the attack run finished a minute before. That stop
was repeated 15 times at `per_cpu_timers=1` (5 with network streams in flight, 5 after the attack
workload, 5 with it still running): 0 cores, and no `io-sock`, dumper or signal entry in the system
log (`evidence/defects/io_sock_core_on_shutdown.txt`). The cause of the two cores is not shown, they
do not reproduce, and nothing in the evidence run can make one: the sysctl is 0, no step dumps, and
the dumper directory is checked at the end of the run.

A side finding from these runs, root-caused: after 19 starts a guest image stops booting ("Can't mount
/boot, /system, /data"). QEMU's vmdk driver adds a `parentCID` line to the 512-byte descriptor
`disk-qemu.vmdk` at every start; the 20th cuts the extent line, and the guest sees no disk. The disk
data is intact. `~/bin/qnx-guest.sh` now opens the raw `disk-qemu` (`format=raw`), which has no descriptor.

## 4. Things the pass found, in the order it found them

1. **Tick phase** (design 5.3.2, probes D8 and D9). A request "at the next
   tick" was served a tick late on some boots; fixed in the QNX layer and in the
   canary.
2. **Disk of the guest** is 64 MB and qnx6 returns deleted blocks only at a
   `sync`. Every scenario is gzipped when it ends, `need_space` checks before each,
   `quiet_run.sh` clears the guest first and syncs before stopping it. Killing
   QEMU in the middle of a commit leaves an image that does not mount: rebuild it
   with `~/bin/qnx-guest.sh build budgetd` after moving `output/` aside.
3. **m04/m10**: restore was O(N^2) (design 11).
4. **Server priority** (design 5.3.4 items 2 and 4): senders are lowered first,
   and held low while the server is busy (design 6.2).
5. **procfs tail** (probe D11): restore reads no `/proc`.
6. **Random generator** wrote about 1 in 100 programs that `hogcheck` refused.
7. **Report**: late releases are split into canary late, budgetd's own events late
   and attributable to the capped group; S2's overshoot windows are joined to the
   CPU-0 canary.
8. **Wake timer**: one one-shot per tick, half a tick early (design 5.3.2).
9. **io-sock, `pipe` and process churn** (design 5.3.4 items 5 to 7).

## 5. Decisions made (technical, per CLAUDE.md)

- S4 reworked to `setprio` escapes.
- A POLL/RESCAN entry is due within half a tick of a pulse; WINDOW stays strict.
- Canary: sleeps half a tick after its last wake.
- The restore no longer reads `/proc`.
- Senders are lowered before the server, and held while a server has a message.
- Evidence files over 100 KB are gzipped on the guest.
- `net.inet.tcp.per_cpu_timers=0` in the deploy and the full run (the valkey-qnx
  entry found the deadlock; budgetd's guest reproduces it).
- L14 is stated and measured and not fixed: coalescing the process-list diff would
  add to the escape allowance that the registered rule carries, so it needs its own
  rule and its own run.
- The attack judges still count any miss as a breach; `summary.md` shows the
  attribution next to it.
- Narration: formal third-person explanation, an opening of its own (a robot arm
  on a packaging line), numbers only from `evidence/final/`.

## 6. Setup facts for the next session

- Work in WSL Ubuntu, `/home/arvind/qnx/budgetd`. Run WSL commands as
  `wsl -d Ubuntu -u root -- su - arvind -c "..."`; write scripts to
  `/home/arvind/scratch/budgetd/` instead of fighting quotes.
- `~/bin/qnx-guest.sh status|start|stop`; the guest is ssh port 2302. Sync before a
  stop (`scripts/host/guest.sh ssh 'sync; sleep 3; sync'`).
- `scripts/qnx/trace_send.sh PROGRAM.hog [SECONDS] [LATE_US]` runs one attack with the
  kernel trace (`docs/windows-runbook.md` 4a); `scripts/qnx/diag_send.sh` a watcher.
- The memory guard of the PC (`C:\Users\arvin\qnx-monitor\memguard.ps1`) kills QEMU
  at 90% commit: run one guest at a time and stop it when done.
- Never commit SDK files, images, cores, or keys; none are in the tree.
