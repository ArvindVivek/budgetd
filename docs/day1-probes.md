# Day-1 probes

Six small C programs settle the questions the design cannot answer from
the documentation alone. D1 to D3 were written before any QNX machine
existed; D4 and D5 were added on 2026-11-30 to pin down two things the first
run showed, and D6 was added the same day after scenario S3 failed on the
guest. Run them first on the QNX 8.0 guest (QEMU/KVM inside WSL2),
before running Budgetd itself. The results of the first run are at the end
of this file. Each one answers a design decision, and each failure has a
planned fallback, so a bad result changes the plan without stopping it.

Build in WSL (QNX SDP 8.0 environment loaded): `make qnx`. The binaries
land in `build/qnx/`. Copy them to the guest and run them as root with
`scripts/qnx/run_probes.sh` (`docs/windows-runbook.md`).

Output format, one line per check, easy to grep:

    PROBE <id> <check> PASS|FAIL|INFO <detail>

Save the full output of each probe as `evidence/day1/<probe>.txt`, plus the
CSV lines from D1 as `evidence/day1/p1_overshoot.csv`.

On any host, `make check-qnx` parses all six files against
`tests/qnx_shim/` (our own transcription of the documented prototypes), so
argument counts and names are checked before a QNX machine exists. That check proves
nothing about behavior. That is what these probes are for.

## D1: `p1_cputimer` (CPU-time timer on another process)

Usage: `p1_cputimer [iterations]` (default 200). It forks a victim that
spins, and arms a 2 ms CPU-time budget on the victim's process clock,
`iterations` times. It runs two phases: `pinned1` (one spinning thread on
CPU 1) and `unpinned4` (four spinning threads, free to use any CPU). The
probe itself runs at FIFO 50 on CPU 0.

Since 2026-11-30 the victim's main thread only waits, at FIFO 10, and the
spinning is done by extra threads at FIFO 9. In the first layout the main
thread was one of four FIFO 10 spinners; that process could not be killed
and the guest stopped answering, four times (see D5).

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
| `baseline_clean` | 0 misses in `quiet` | misses with no attack | the guest is too noisy; fix setup first |
| `flood_starves_loop` | misses in `flood` (the attack reproduces) | no misses | S11 needs a stronger flood (raise `work_us`) |
| `attacker_clock_tiny` | flooder CPU × 10 < server CPU | the flooder's clock grows | S11 arm (a) prediction |
| `server_demotion_relapses` | after demoting the server, its `priority` goes above 5 again | no relapse | S11 arm (b) prediction; the inheritance model in the simulator |
| `relapse_keeps_real_priority` | INFO: whether `real_priority` stays 5 during the relapse (the design predicted it would) | — | whether a demoted server can be told from a restored one by reading `real_priority` |
| `blocked_pid_names_server` | send-blocked flooder threads show `blocked.connect.pid` equal to the server's pid | the field is wrong or empty | information only since 2026-11-30: `demote_senders` no longer reads this field (design 6.1) |
| `sender_demotion_fixes` | after demoting the flooder, 0 misses and max lateness ≤ B (J0 + 7 ms) | misses remain | S11 arm (c) works at all |

Fallbacks:

- `blocked_pid_names_server` FAIL → no change to budgetd: since 2026-11-30
  `demote_senders` lowers every thread of every other group's members and
  does not look at the field (design 6.1). Still update the shim comment
  marked FROM MEMORY in `tests/qnx_shim/sys/procfs.h` with the real layout.
- D3 has one flooder thread, so it cannot show the late-sender gap of design
  6.1. `tests/attacks/001-late-sender.hog` under S11 arm (c) is the check on
  QNX for that.
- `sender_demotion_fixes` FAIL → S11 is reported as an open leak, with
  numbers, and L8 stays "not covered" in the honest map.

A phase has 199 releases that can be judged. `missed` is 199 minus the
releases that ran on time, so a loop that never ran at all counts 199 misses,
and a wake that carries over from the phase before is charged to that phase.

## D4: `p4_timergrid` (three ways to learn that a budget is used)

Usage: `p4_timergrid [trials]` (default 300). Added 2026-11-30 after D1
failed `overshoot`. One victim thread spins at FIFO 9 on CPU 1. For budgets
of 0.5, 2, 3 and 10 ms, and for each of three methods, the probe measures
how much CPU the victim had used past the budget when the probe learned of
it. Every trial starts at a different point inside a tick.

| Check | PASS means | FAIL means | Answers |
|-------|------------|------------|---------|
| `tick_timer_every_tick` | 2000 pulses of a one-tick periodic `CLOCK_MONOTONIC` timer took 2000 ticks | pulses came slower than one per tick | polling on every tick is possible at all |
| `overshoot method=process_timer` | worst overshoot < tick + 0.5 ms | it is a tick + 0.5 ms or more | L1 = P for `budgetd -m timer` |
| `overshoot method=thread_timer` | the same, for a timer on one thread's clock | | whether per-thread timers would be an option |
| `overshoot method=tick_poll` | the same, reading the process clock on every tick | | L1 = P for the default mode |

CSV lines: `p4,<method>,<budget_us>,<trial>,<overshoot_ns>`.

## D5: `p5_kill` (when does a process of spinning FIFO threads die?)

Added 2026-11-30. Seven shapes of victim, each sent one signal; INFO lines
only. It is not part of `run_probes.sh`. Every spinner is below priority 10
or pinned to CPU 1, so the guest stays reachable.

## D6: `p6_sporadic` (SCHED_SPORADIC across processes)

Added 2026-11-30 after scenario S3 (`budget create --sporadic`, an 8-thread
hog, 2 ms per 10 ms) missed 11 907 of 12 000 loop deadlines on the guest.
The question: what does kernel `SCHED_SPORADIC`, set from another process
with `SchedSet(pid, tid, ...)`, do to a group of spinning threads?

Each case forks a child with N threads spinning at FIFO 30 on one CPU. The
parent puts each of them under `SCHED_SPORADIC` with high priority 30, low
priority 5, the given budget and a 10 ms replenishment period. A witness
thread at FIFO 20 on the same CPU then spins for 2 s; its own CPU time is
what the child left over. With a working cap of 2 ms in 10 ms the witness
would get about 80% of the CPU. INFO lines only; there is no pass rule.

Result (2026-11-30). These are development numbers from a shared, loaded
host (QEMU/KVM guest inside WSL2). Evidence file:
`evidence/day1/p6_sporadic.txt`.

    one_thread_2ms            threads=1 budget_us=2000 witness_cpu_ms=1446 of_wall_ms=2001
    eight_threads_2ms_each    threads=8 budget_us=2000 witness_cpu_ms=0    of_wall_ms=3700
    eight_threads_250us_each  threads=8 budget_us=250  witness_cpu_ms=546  of_wall_ms=2001
    control_no_sporadic       threads=1                witness_cpu_ms=0

`SchedSet` succeeded in every case and the policy read back as 4. One thread
with a 2 ms budget took 28% of the CPU, not 20%. Eight threads with 2 ms each
starved the witness. Eight threads with 250 us each, which is the 2 ms group
budget split over the threads, took 73%, not 20%. The budget is per thread,
and each thread gets at least about one 1 ms clock tick per period however
small its budget is, so a group of N threads takes at least about N ticks per
period.

What was done about it: Budgetd's sporadic mode (`--sporadic`,
`mode=sporadic`) was removed on 2026-11-30 and scenario S3 was retired
(design sections 4 and 14). Kernel sporadic scheduling cannot cap a
multi-threaded process from outside on QNX 8.0, and an option that silently
does not cap is worse than no option. Demote mode is unaffected.

## Probes added on 2026-12-01 (D7 to D14)

| ID | Program | Question | Where the answer is |
|---|---|---|---|
| D7 | `p7_tickcost` | What does one tick of a lowered group cost? | design 5.3.3 |
| D8 | `p8_tickphase` | Where do the kernel's ticks fall against `CLOCK_MONOTONIC`? | design 5.3.2, `evidence/day1/p8_tickphase.txt` |
| D9 | `p9_clockstep` | Is another process's CPU-time clock fresh when read, or does it move once per tick? | design 5.3.2, `evidence/day1/p9_clockstep.txt` |
| D10 | `p10_watch` | A diagnostic: priority and state of a server's and a hog's threads every 250 us. Its own procfs requests delay the loop, so it shows states, not miss counts | `scripts/qnx/diag_send.sh` |
| D11 | `p11_procfs_latency` | How long does a request to the process manager's procfs take, against `SchedSet` and a clock read? | design 5.3.4 item 3, `evidence/day1/p11_procfs_latency.txt` |
| D12 | `p12_traceloop` | The protected loop, which stops the kernel event trace at its first release that starts late, so that a `tracelogger` in ring mode holds the interval | design 5.3.4 item 4, `scripts/qnx/trace_send.sh` |
| D13 | `p13_inheritset` | A sender queues behind a busy server at a high priority and is lowered again: what brings the server's priority down? Nothing: 15 ways were tried | design 5.3.4 item 4, `evidence/defects/p13_inheritset.txt` |
| D14 | `p14_tracectl` | Controls for the kernel trace from shell scripts: remove the `CLOCK_TIME` events, insert a marker, stop | `scripts/qnx/trace_overshoot.sh` |

## Results of the first run (2026-11-30, development numbers)

Guest: QNX 8.0.0, 2 virtual CPUs, QEMU 10.2 with KVM inside WSL2 on Windows
11, with four other guests running on the same PC. Files: `evidence/day1/`.

| Probe | Result |
|---|---|
| D1 | Every check passes except `overshoot` (pinned): 1.5 to 2.4 ms past the budget, limit 1.5 ms. Unregistered pulse events are accepted. A second timer on the same clock gets EAGAIN. `ClockId(pid, tid)` works across processes |
| D2 | All pass, as root and after the ability lockdown. The `SchedSet` calls for 10 to 13 threads took about 3 us in total (the probe times that loop only, not the thread walk, the journal write or the pulse), against R_cap = 500 us. The whole reaction of Budgetd, measured later from its `exhausted` events, is about 30 us plus 3 us per thread: 36 us for 2 threads, 804 us for 252 (design 11). `fork()` fails with EPERM after the lockdown. Threads born while demoted come up at the demoted priority |
| D3 | All pass. The flood starves the loop completely (199 of 199 releases missed) while the flooder's own clock shows 1.3 ms of CPU against the server's 2.0 s. Demoting the server alone does nothing. Demoting the sender gives 0 misses. One prediction was wrong: `real_priority` is raised by a receive too |
| D4 | The tick timer fires on every tick. Process timer: worst 2.58 ms, FAIL for 3 of 4 budgets. Thread timer: worst 1.28 ms. Tick poll: worst 1.03 ms |
| D6 | See the D6 section above: per-thread sporadic budgets do not cap a group of threads (8 threads at 250 us each took 73% of a CPU against a 20% target) |
| D5 | A victim whose main thread waits always died within 10 ms. A victim whose main thread spins next to equal-priority FIFO siblings was still alive after 3 s in one of two runs when pinned, and in both runs when unpinned with more spinners than CPUs |

What was done about it:

- D1 `overshoot` FAIL. The registered fallback was "measure the real tail,
  add it to the leak as a measured term, and say so; the pre-registered B
  stays as the published claim, so the claim fails openly rather than
  moving". The tail is measured (D4). The claim that a kernel CPU-time timer
  gives L = C + P + R_cap is withdrawn. Budgetd now reads the clocks on every
  tick, the bound was registered again before any scenario ran (design
  5.3.1), and S2 is also run under `budgetd -m timer` against the original B
  so that the original mechanism's result is on the record.
- D3 `real_priority`. Design section 6 arm (b) is corrected. Nothing in
  Budgetd depended on it: `demote_senders` lowers every capped thread and
  does not read the field.
- D5. The hog ends itself from a priority-63 watchdog thread as well as
  `alarm()`, and the probes' victims keep a waiting main thread. A QNX
  system designer should know this independently of Budgetd: SIGKILL is not
  a remedy for a runaway FIFO process on a CPU it has saturated.

## After the probes

1. Commit `evidence/day1/`.
2. Update the "Checked" column in design section 8 for every API the probes
   exercised.
3. Replace the simulator defaults (reaction cost, overshoot) with the
   measured values (`build-plan.md` task W3).
