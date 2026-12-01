# Research

Collected 2026-11-28. Quotes are copied from the pages named. Where a page
could not be opened, the entry says so, and nothing from it is quoted as
fact.

## 1. The gap in QNX 8.0

- The 8.0 discontinuation notice lists the adaptive partitioning scheduler
  (APS) as discontinued
  ([discontinuation notice, general](https://www.qnx.com/developers/docs/relnotes8.0/com.qnx.doc.discontinuation_notice/topic/general.html);
  kernel items at
  [kernel.html](https://www.qnx.com/developers/docs/relnotes8.0/com.qnx.doc.discontinuation_notice/topic/kernel.html)).
- The reason given in community discussion (a search-result summary of a
  QNX forum thread; the thread itself could not be opened, so this is a
  paraphrase, not a quote): APS "doesn't fit with the new scheduler design,
  which guarantees constant time, low-latency, scheduling".
- What 8.0 offers instead is per thread. `SCHED_SPORADIC` must be set on each
  thread
  ([sporadic scheduling](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.sys_arch/topic/kernel_Sporadic_scheduling.html)).
  Probe D6 (2026-11-30, `docs/day1-probes.md`) measured that setting it from
  another process on 8 spinning threads, with a 2 ms group budget per 10 ms
  split as 250 us per thread, let the group take 73% of a CPU, so Budgetd
  does not use it and has no sporadic mode.
  `RLIMIT_CPU` through `prlimit` is a total CPU-time limit, not a share per
  window ([prlimit](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/p/prlimit.html)).
- The building blocks for a user-space cap are documented:
  - cross-process CPU clocks: "A process always has permission to obtain the
    CPU-time clock ID of another process"
    ([clock_getcpuclockid](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/clock_getcpuclockid.html));
  - timers on those clocks, with the limit "only one timer in the whole
    system can be using a specific thread's or process's CPU-time clock ID"
    ([timer_create](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/t/timer_create.html));
  - priority changes on other processes' threads
    ([SchedSet](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/schedset.html)).
- Timer precision: "the actual amount of time used is at least the amount you
  specified but less than the same amount plus the clock period"
  ([timing execution times](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/timing_execution_times.html)).
- A documentation conflict that probe D1 settles. `timer_create` says "The
  event doesn't need to be registered". `sigevent` says registered events
  are required unless procnto runs with `-U`
  ([sigevent](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/sigevent.html)).

## 2. Academic context

- An RTAS 2022 paper on CPU budgets (DOI 10.1109/RTAS54340.2022.00025,
  [IEEE Xplore](https://ieeexplore.ieee.org/document/9804608)). Not opened.
  Cited as context only.
- Related RTAS 2023 work
  ([Becker et al., PDF](https://iris.sssup.it/bitstream/11382/559313/1/Becker_RTAS2023.pdf)).
  Cited as context only.
- The bound in `design.md` section 5 is standard fixed-priority response-time
  analysis, with each capped group modeled as a periodic interferer that can
  release up to L per window, plus one extra window for edge alignment.

## 3. Market (estimates from analyst summaries, not verified primary data)

| Source | Figure |
|--------|--------|
| [Market Research Future, RTOS](https://www.marketresearchfuture.com/de/reports/real-time-operating-system-market-34731) | USD 6.42 B in 2025 to 13.12 B by 2035, 7.41% CAGR |
| Research Nester | USD 7.22 B (RTOS) |
| Global Growth Insights | USD 1.73 B (RTOS). The spread between firms shows how soft these numbers are |
| [Technavio, embedded software](https://www.technavio.com/report/embedded-software-market-industry-analysis) | + USD 10.08 B over 2025 to 2029, 9.8% CAGR |
| [QNX, newswire](https://www.newswire.com/news/qnx-embedded-technology-now-powering-more-than-275-million-vehicles-on-the-road) | QNX in more than 275 million vehicles |
| [Automotive World](https://www.automotiveworld.com/news-releases/blackberry-qnx-embedded-technology-powers-255-million-vehicles-on-the-road-today/) | earlier figure: 255 million |

The point for Budgetd is narrower than any market number. Teams moving from
7.x to 8.0 that relied on APS to contain third-party code lose that tool, and
the replacement they are offered works per thread and needs the code to opt
in.

## 4. Prior art in this hackathon

Repos created from 2026-10-01 on, found by GitHub search. Devpost project
pages returned HTTP 403, so project-page claims are not verified.

### Siege, [Siddhartha20242/siege-qnx](https://github.com/Siddhartha20242/siege-qnx)

An attack harness that measures hardening profiles against hostile neighbors.

- Its "budget" profile: "`SCHED_SPORADIC` | An attacker that has used 10 ms
  of CPU in a 100 ms period is demoted to priority 2 until the period is
  replenished". This is per-thread sporadic scheduling on programs Siege
  launches itself.
- It states: "No adaptive partitioning. It is not part of the free SDP."
- `workflood` attack at priority 30, failed runs per profile (none / prio /
  isolate / budget): "**15/15** | 1/15 | **15/15** | **15/15**". The README
  says: "Giving the pipeline its own CPU, or demoting the attacker after a CPU
  budget, does nothing, because the attacker is not taking CPU."
- CPU hog at priority 20: 15/15 failures with no hardening, 1/15 with the
  budget profile.
- Attack-boundary learner (`docs/frontier.md`): "`./siege frontier` can
  instead learn the boundary: a logistic regression on priority and log
  request rate (about 30 lines of numpy, trained from scratch) is fitted to
  the cells run so far, and the next cell is the one it is least sure about".
  The README reports it as "3 to 5 points more accurate than random choice, a
  modest gain."

How Budgetd relates: Siege measured the IPC flood as unsolved by a CPU
budget. Budgetd's S11 reproduces that failure on purpose (arm a), then shows a
specific fix (arm c). Budgetd's red team searches program structure, not a
two-dimensional grid (design section 12).

### antiTOUT, [LeDenti/antitout-qnx](https://github.com/LeDenti/antitout-qnx) (created 2026-11-20)

A supervisor that quarantines foreign high-priority processes.

- `quarantine()` sets "every thread to priority 1" with
  `SchedSet(pid, tid, SCHED_NOCHANGE, &sp)`.
- README: "Foreign process at FIFO 45 (above the 40 loop) | `QUARANTINE` 45
  -> 1 via `SchedSet`". A relapse gets SIGKILL.
- Code comment: "real_priority, not priority: a server held at 1 inherits its
  client's priority while it serves a message (QNX priority inheritance).
  That is not a relapse."
- Its first hunt killed `devb-eide`, `pci-server` and `slogger2`, which
  shows the danger of acting on processes nobody chose.
- No budget and no window. A process is either trusted or quarantined.

How Budgetd relates: the same demotion mechanism, used for a different
policy (a share per window). Budgetd only acts on processes put into a group,
and it never kills by default. That is the lesson of the `devb-eide`
incident.

### pulseguard, [abhisuman2001/pulseguard](https://github.com/abhisuman2001/pulseguard) (created 2026-11-26)

- README API table: "**`SCHED_SPORADIC`** (`sched_ss_low_priority`,
  `sched_ss_init_budget`, `sched_ss_repl_period`) | `main` in
  `src/aiguard/aiguard.c` | Kernel-enforced CPU budget for the AI, the QNX 8.0
  answer to 'what if the model runs away'".
- It does not mention APS. It caps its own AI thread, which it wrote.

### CortexCage, likely [fokrulanthro16-eng/qnx-cortex-cage](https://github.com/fokrulanthro16-eng/qnx-cortex-cage) (created 2026-11-05)

The link between the repo and the Devpost entry is not confirmed (Devpost
returned 403).

- README: "scheduled under `SCHED_SPORADIC` (Priority 15, low priority 5,
  15ms budget per 50ms period) to eliminate CPU thread starvation".
- Its own threads, opted in.

### Other overlap

| Repo | Created | Overlap |
|------|---------|---------|
| [himanshu748/dosekeeper](https://github.com/himanshu748/dosekeeper) | 2026-11-23 | medium: sporadic scheduling on its own load generator |
| [Tradoooo/cadence](https://github.com/Tradoooo/cadence) | 2026-11-13 | low: documents that APS is gone (finds the "APS is no longer supported" string in procnto) |
| [poowa-gg/aurapulse-qnx](https://github.com/poowa-gg/aurapulse-qnx) | — | low |
| [Sebastian320CA/ChaosBrake](https://github.com/Sebastian320CA/ChaosBrake) | — | low |
| [vinit1009/deadline-ci](https://github.com/vinit1009/deadline-ci) | — | low |
| [mannasync-cpu/qnx-vitalpulse-rt](https://github.com/mannasync-cpu/qnx-vitalpulse-rt) | — | claims APS on 8.0 through `SchedCtl(SCHED_APS_CREATE_PARTITION)`, although APS is discontinued in 8.0 |
| [Torpedas/qnxscope](https://github.com/Torpedas/qnxscope) | — | also claims APS on 8.0 without checking |

### Summary

No repo found ships a service that caps the CPU share of unmodified processes
on QNX 8.0. Every sporadic entry caps threads it wrote. Siege measured the
IPC-flood weakness and antiTOUT met the priority-inheritance trap, and both
are credited in `design.md` section 6. The two repos that claim APS on 8.0
show that the gap is real, and that people miss it.

## 5. Facts the design depends on, still to confirm on day 1

| Fact | Status | Probe |
|------|--------|-------|
| Cross-process CPU-time timer with a pulse | documented, conflict on registration | D1 |
| Overshoot under one tick when pinned | documented | D1 |
| `SchedSet` SCHED_SETPRIO across processes under the lockdown | documented | D2 |
| Walk and demote 8 threads in under 0.5 ms | estimate | D2 |
| `procfs_status.blocked.connect.pid` names the server | from memory | D3 |
| Server inheritance relapse after demotion | documented (ChannelCreate) | D3 |
