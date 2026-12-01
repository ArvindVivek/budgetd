# Day-1 probes on QNX 8.0 (development run, 2026-11-30)

Guest: QNX 8.0.0 x86_64, 2 virtual CPUs, 1 GB, built with `mkqnximage` and run
under QEMU 10.2 with KVM inside WSL2 (Ubuntu 26.04) on Windows 11. The virtual
CPUs are nested under Hyper-V, and four other QEMU guests were running on the
same 24-thread PC during this run. Every time below is a development number
from that noisy machine, not the final evidence run.

Produced by `sh /tmp/budgetd/scripts/run_probes.sh` (D1 to D4) and
`/tmp/budgetd/bin/p5_kill` (D5) at commit-time sources; see `env.txt`.

| File | What it is |
|---|---|
| `env.txt` | `uname -a` and `pidin info` of the guest |
| `p1_cputimer.txt`, `p1_overshoot.csv` | D1: CPU-time timer on another process |
| `p2_schedset.txt` | D2: priority walk, demotion, restore, ability lockdown |
| `p3_ipcflood.txt` | D3: priority inheritance through a shared server |
| `p4_timergrid.txt`, `p4_overshoot.csv` | D4: process timer vs thread timer vs polling every tick |
| `p5_kill.txt`, `p5_kill_first_run.txt` | D5: when a process of spinning FIFO threads dies (two runs; case 6 differs) |
| `kill_hang_pidin.txt` | `pidin` taken by a priority-63 watchdog while the guest was hung in the first D1 run |
| `failing.txt` | every PROBE line that is not PASS or INFO |

## What failed

D1 `overshoot` (pinned) and D4 `overshoot method=process_timer`: a timer on a
process CPU-time clock fires up to about 2.6 ms after the budget is used
(limit: one tick + R_cap = 1.5 ms). A timer on one thread's clock, and reading
the process clock on every tick, both stay under 1.3 ms. Budgetd therefore
polls on every tick by default from 2026-11-30 and the bound was registered
again for that (docs/design.md section 5.3).

## What was learned without a pass rule

* D3: the server's `real_priority` is raised by a receive too (the design
  predicted it would stay at the demoted value).
* D5 and `kill_hang_pidin.txt`: SIGKILL does not end a process while the
  thread that must act on it is READY behind a spinning SCHED_FIFO thread of
  the same priority, and unpinned FIFO spinners at priority 10 or above on
  every CPU stop the guest from doing anything else. The probes and the hog
  were changed so that neither can happen in a run.
