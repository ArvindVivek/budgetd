# Day-1 probes

Three small C programs settle the questions the design cannot answer from
the documentation alone. Run them first on the QNX 8.0 VM, before building
Budgetd itself. Each one answers a design decision, and each failure has a
planned fallback, so a bad result changes the plan without stopping it.

Build on Windows (QNX SDP 8.0 environment loaded): `make qnx`. The binaries
land in `build/qnx/`. Copy them to the VM and run them as root
(`docs/windows-runbook.md` step 4).

Output format, one line per check, easy to grep:

    PROBE <id> <check> PASS|FAIL|INFO <detail>

Save the full output of each probe as `evidence/day1/<probe>.txt`, plus the
CSV lines from D1 as `evidence/day1/p1_overshoot.csv`.

On the Mac, `make check-qnx` parses all three files against
`tests/qnx_shim/` (our own transcription of the documented prototypes), so
argument counts and names are checked before the VM exists. That check proves
nothing about behavior. That is what these probes are for.

## D1: `p1_cputimer` (CPU-time timer on another process)

Usage: `p1_cputimer [iterations]` (default 200). It forks a victim at FIFO 10
that spins, and arms a 2 ms CPU-time budget on the victim's process clock,
`iterations` times. It runs two phases: `pinned1` (one victim thread on CPU 1)
and `unpinned4` (four threads, free to use any CPU). The probe itself runs at
FIFO 50 on CPU 0.

| Check | PASS means | FAIL means | Answers |
|-------|------------|------------|---------|
| `tick` | INFO: `clock_getres` value | — | P in the bound |
| `getcpuclockid` | `clock_getcpuclockid(victim)` works; `ClockId(pid,0)` printed for comparison | no cross-process clock | the whole timer design |
| `read_other_clock` | `clock_gettime` on the victim's clock moves while it spins | clock does not move or cannot be read | accounting |
| `timer_on_other_clock` | `timer_create` on that clock with a pulse succeeds. The detail says `unregistered` or `registered` | both event forms refused | timer mode vs poll mode as the default |
| `second_timer_eagain` | a second timer on the same clock gets EAGAIN, as documented | some other result | poll-mode trigger (L7) |
| `pulse_delivered` | every armed timer delivered its pulse before the 1 s watchdog | a missed pulse | timer mode is reliable |
| `never_early` | no expiry before 2 ms of CPU was used | an early expiry | accounting baseline |
| `overshoot` | pinned: max overshoot < tick + 0.5 ms. Unpinned: INFO only, with the max | pinned overshoot ≥ tick + 0.5 ms | L1 = P holds; the unpinned number is the multi-CPU note in design section 2 |
| `thread_clock_other_process` | INFO: whether `ClockId(pid, tid)` works across processes | — | whether per-thread timers are an option later |

CSV lines: `p1,<phase>,<iter>,<overshoot_ns>,<wall_ns>`.

Fallbacks:

- `timer_on_other_clock` FAIL → poll mode becomes the default. It reads the
  member clocks every tick from a `CLOCK_MONOTONIC` timer. The bound uses the
  poll formula (L = C + 2P + R, so B = J0 + 9 ms in the demo). Section 5.3 of the
  design is updated in a commit that states the reason.
- `overshoot` FAIL (pinned) → measure the real tail, add it to the leak as a
  measured term, and say so in the report. The pre-registered B stays as the
  published claim, so the claim fails openly rather than moving.

## D2: `p2_schedset` (demotion walk and least privilege)

Usage: `p2_schedset [threads]` (default 8). The victim has that many threads
at FIFO 30 sleeping, plus a spawner thread that creates a new thread every
50 ms. The probe walks the victim's threads with `DCMD_PROC_TIDSTATUS`,
demotes each one to 5 with `SchedSet(..., SCHED_SETPRIO, ...)`, reads the
priorities back, and restores them. It does this once as root, then again
after the `procmgr_ability` lockdown from design section 9.

| Check | PASS means | FAIL means | Answers |
|-------|------------|------------|---------|
| `proc_open` | `/proc/<pid>/ctl` (or `/as`) opens | neither path opens | thread walk path |
| `proc_info` | `DCMD_PROC_INFO` returns pid, parent, thread count, start time | devctl fails | member identity |
| `tidstatus` | the walk finds every victim thread and stops at ESRCH | wrong count or no ESRCH | enumeration rule |
| `demote` | every `SchedSet` call returned EOK | EPERM or another errno | SCHED_SETPRIO across processes |
| `reaction_walk` | walk plus demotion finished under R_cap = 0.5 ms (time from `ClockCycles`) | it took longer | R_cap in the bound (A4) |
| `readback_demoted` | `SchedGet` shows 5 on every thread | some thread still high | demotion actually applies |
| `newborn_inherits_demotion` | INFO: whether threads born while demoted come up at 5 | — | size of L5, the rescan need |
| `restore` | every restore `SchedSet` returned EOK | an error | restore path |
| `readback_restored` | every thread back at 30 | some thread wrong | restore applies |
| `ability_lockdown` | `procmgr_ability` returned EOK | refused | section 9 list is valid |
| `lockdown_effective` | after the lockdown, `fork()` fails and the round trip above still passes | fork works, or demotion broke | least privilege is real and sufficient |

Fallbacks:

- `reaction_walk` FAIL → measure R at 8 and 16 threads. If R grows with the
  thread count, cap demo groups at the count that fits, and give the cost per
  thread in the report. R_cap stays pre-registered.
- `lockdown_effective` FAIL because demotion broke → find the missing ability
  by adding one at a time, then update section 9.

## D3: `p3_ipcflood` (IPC flood and priority inheritance)

Usage: `p3_ipcflood [work_us]` (default 2000). It runs a server at FIFO 10
on a default channel (so priority inheritance is on), a flooder at FIFO 30
sending to it in a loop, and a 100 Hz control loop at FIFO 20 with 1 ms of
work, all on CPU 1. The orchestrator on CPU 0 at FIFO 50 runs four 2 s
phases: `quiet`, `flood`, `demote_server` and `demote_senders`. It samples
procfs every 10 ms.

| Check | PASS means | FAIL means | Answers |
|-------|------------|------------|---------|
| `phase` | INFO per phase: misses, max lateness, wakes | — | raw numbers for the report |
| `baseline_clean` | 0 misses in `quiet` | misses with no attack | the VM is too noisy; fix setup first |
| `flood_starves_loop` | misses in `flood` (the attack reproduces) | no misses | S11 needs a stronger flood (raise `work_us`) |
| `attacker_clock_tiny` | flooder CPU × 10 < server CPU | the flooder's clock grows | S11 arm (a) prediction |
| `server_demotion_relapses` | after demoting the server, its `priority` goes above 5 while `real_priority` stays 5 | no relapse | S11 arm (b) prediction; the inheritance model in the simulator |
| `blocked_pid_names_server` | send-blocked flooder threads show `blocked.connect.pid` equal to the server's pid | the field is wrong or empty | information only since 2026-11-30: `demote_senders` no longer reads this field (design 6.1) |
| `sender_demotion_fixes` | after demoting the flooder, 0 misses and max lateness ≤ B (J0 + 7 ms) | misses remain | S11 arm (c) works at all |

Fallbacks:

- `blocked_pid_names_server` FAIL → no change to budgetd: since 2026-11-30
  `demote_senders` lowers every thread of every other group's members and
  does not look at the field (design 6.1). Still update the shim comment
  marked FROM MEMORY in `tests/qnx_shim/sys/procfs.h` with the real layout.
- D3 has one flooder thread, so it cannot show the late-sender gap of design
  6.1. `tests/attacks/001-late-sender.hog` under S11 arm (c) is the VM check
  for that.
- `sender_demotion_fixes` FAIL → S11 is reported as an open leak, with
  numbers, and L8 stays "not covered" in the honest map.

## After the probes

1. Commit `evidence/day1/`.
2. Update the "Checked" column in design section 8 for every API the probes
   exercised.
3. Replace the simulator defaults (reaction cost, overshoot) with the
   measured values (`build-plan.md` task W3).
