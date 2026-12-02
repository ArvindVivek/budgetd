# Budgetd design

Budgetd puts CPU budget caps on QNX 8.0 as a service. You can cap whole
processes you did not write, and the docs give an honest map of what still
leaks past a cap.

You name a group, give it a budget ("2 ms of CPU every 10 ms"), and put
processes in it. Budgetd reads each member's CPU-time clock on every clock
tick. When the
group's budget is used up, it lowers every member thread to a background
priority until the window ends. It needs no source changes, no relinking and
no kernel module. It is one resource manager at `/dev/budget` and a small
command-line tool, `budget`.

Status of this document: frozen for the Mac phase on 2026-11-28. The numbers
in section 5.3 are pre-registered. They do not change after the first VM run;
if they must change, the change is a new commit with its reason, and the
evidence report shows both versions.

**Registered again on 2026-11-30, before any scenario ran on QNX.** The first
day-1 probe run on QNX 8.0 failed its timer check: a timer on a process
CPU-time clock fires up to two ticks late, not one. Budgetd now reads the
clocks on every tick instead, and the two leak formulas changed places.
Section 5.3.1 gives the measurement, what changed and what did not. The demo
numbers (L = 3.5 ms, B = J0 + 7 ms) are the same as before.

Contents

1. Why it exists
2. What it caps, and what leaks (the honest map)
3. Architecture
4. Group state machine and demotion policy
5. The bound, in scheduler terms
6. Named scenario: the IPC flood
7. Interfaces: `/dev/budget`, devctl, text, CLI
8. QNX 8.0 APIs used, with documentation URLs
9. Abilities (least privilege)
10. The hog language
11. The host scheduler simulator
12. The AI red team
13. Journal, crashes and fail-open
14. Scenarios S0 to S11
15. Repository layout
16. Moving from APS (secondary)

---

## 1. Why it exists

QNX 7.x had the adaptive partitioning scheduler (APS), which could fence a
set of threads to a CPU share. The QNX 8.0
[discontinuation notice](https://www.qnx.com/developers/docs/relnotes8.0/com.qnx.doc.discontinuation_notice/topic/general.html)
lists it as discontinued.
What 8.0 offers instead works per thread. `SCHED_SPORADIC` limits one thread
that opts in, and `RLIMIT_CPU` (`prlimit`) is a total limit, not a share.
Neither caps a whole third-party process that keeps creating threads.
Probe D6 measured this for `SCHED_SPORADIC` set from another process (section
4, "Sporadic mode, removed").

Other entries in this hackathon use `SCHED_SPORADIC` on threads they start
themselves (`docs/research.md` section 4). Budgetd is a different thing. It is
a system service that caps processes it did not start, and it reports, with
numbers, where the cap is weak.

Budgetd does not replace APS, and this document does not claim it does. APS
was in the kernel scheduler. Budgetd is a user-space supervisor that turns
priorities. Section 16 maps the APS commands onto Budgetd for people moving
from 7.1, and lists the differences.

## 2. What it caps, and what leaks (the honest map)

The guarantee is about time on a CPU at or above a protected priority. Every
leak below has a name, a size, and a scenario that measures it. The bound in
section 5 adds up the leaks it covers. The leaks it does not cover are listed
as out of scope, so they are never hidden inside a "pass".

| # | Leak | Size per window | Covered by the bound? | Measured in |
|---|------|-----------------|-----------------------|-------------|
| L1 | Tick granularity. Budgetd reads each member's CPU clock on every clock tick, so it sees the budget used up to one tick late | up to P (one tick, 1 ms by default) | yes | D4, S2 |
| L2 | Reaction. Pulse delivery, re-reading clocks, and walking threads with `SchedSet` | up to R, capped at R_cap = 0.5 ms | yes, and enforced: a demotion slower than R_cap is logged as a bound breach | D2, S2 |
| L3 | Window edge. A group can spend C at the end of one window and C again at the start of the next | the `+1` window in the interference sum | yes | S6 |
| L4 | Critical budget. Threads at or above `critical_prio` may spend Bc more | Bc | yes | S2 with `-c` |
| L5 | New threads created with an explicit high priority while the group is demoted. Also a thread created at the member's normal priority while the demotion walk is under way: the walk works from a list taken a moment earlier and misses it (seen in the simulator on 2026-11-30, section 6.1) | until the next rescan: S + P + R (S = W/2) | yes, as a separate escape allowance (section 5.2) | S4 |
| L6 | A member raising its own priority while demoted | S + P + R | yes, escape allowance | red team |
| L7 | Kernel-timer mode (`budgetd -m timer`). A timer on a process CPU-time clock fires up to two ticks late on QNX 8.0 | one extra P | yes (the `extra_tick` term) | D1, D4, S7 |
| L8 | Work a shared server does on the member's behalf (QNX priority inheritance) | unbounded unless handled | only with a server member and `demote_senders`, which lowers every capped thread while the server's group is exhausted (changed 2026-11-30, section 6.1) and holds them while a server is mid-message (changed 2026-12-01, section 6.2); what is left is L13 | S11 (section 6) |
| L9 | Mutex priority inheritance. A demoted thread holding a lock wanted by a higher-priority thread is boosted while it holds the lock | the length of the critical section | no, out of scope | documented |
| L10 | Interrupt service threads and kernel time that no member's CPU clock records | not attributable | no, out of scope | documented |
| L11 | Host stalls. The test machine is a QEMU/KVM guest inside WSL2 on Windows 11, so the host can take a virtual CPU away. A stall of budgetd's CPU lengthens the overshoot at exhaustion (L1) by the stall: `overshoot <= P + R_cap + stall` (section 5.3.2) | not visible to the guest | no. Measured next to every run by the `canary` tool, and in S2 by a second canary on budgetd's CPU; reported, never excused (section 5.4) | every run, S2 |
| L12 | Budgetd's own CPU use, if it shares the protected CPU | counted in J0 in the demo layout (Budgetd on CPU 0) | through J0 | S9 |
| L13 | A sender put back to a high priority that queues behind a busy server lifts the server to its priority until the message ends, and nothing from outside lowers it (probe D13, section 5.3.4). The hold of section 6.2 keeps lowered senders low while a server is mid-message and releases them after a quiet window | up to the rest of one message of the server (16 to 28 ms for the random program `random-03`), once per release of the held senders, if a sender could queue behind it | no. A registered limit, measured: 0 of 112 528 releases delayed by a lifted server in 20 traced runs of `random-03` and `x1` (the three releases over 3 ms, longest 4.34 ms, were the machine's, and occur with no budgetd running, section 5.3.4 item 4b) | S11 (c), S10, probe D13 |
| L14 | Process creation rate. Every process create or death event makes budgetd read the whole process list (section 5.3.4 item 7) | budgetd's own CPU: 0.9%, 30% and 43% of one CPU at 0, about 100 and about 65 rounds a second of four short processes; with a running capped group and six such loops a command to budgetd did not complete in 100 s | no, out of scope: a sustained creation rate of hundreds of processes a second, from anywhere on the machine | `evidence/defects/process_churn.txt` |

Two smaller notes:

- **Multiple CPUs.** A member with threads on k CPUs uses its budget up to k
  times faster in wall time, and its process clock can overshoot by up to
  k·P of CPU time. The interference on any single CPU still stays within
  P + R of wall time after exhaustion, so L per window holds for the
  protected CPU. Probe D1 measures both the pinned case and the unpinned case.
- **Server inversion.** When a demoted hog's request occupies a shared server,
  an unbudgeted client of that server can wait behind it at the background
  priority. The demo loop does not call the server. This case is documented,
  not solved.

## 3. Architecture

```
            budget (CLI) ──devctl / text──►  /dev/budget  (resmgr in budgetd)
                                                  │
         ┌────────────────────────────────────────┼─────────────────────────┐
         │ budgetd                                ▼                         │
         │   target/qnx/resmgr.c   target/qnx/main.c   (one dispatch thread)│
         │          │                     │  pulses: EXHAUSTED WINDOW PROC  │
         │          ▼                     ▼          RESCAN                 │
         │   target/core  (portable C11: groups, accounting, demotion,      │
         │                 bound, config parser, text formatter)            │
         │          │ plat_ops_t  (target/core/plat.h)                       │
         └──────────┼───────────────────────────────────────────────────────┘
          ┌─────────┴───────────┬──────────────────────────┐
   target/qnx/plat_qnx.c   host/sim/plat_sim.c       tests/plat_fake.c
   (real kernel calls)     (discrete-event scheduler) (scripted, for unit tests)
```

- **Portable core (`target/core/`).** Strict C11 with no OS headers. It holds
  all policy: group accounting, the state machine, choosing which threads to
  demote, restoring them, the bound calculator, the config and text formats,
  and the hog-language parser. It talks to the OS only through
  `plat_ops_t` (`target/core/plat.h`), and every call returns 0 or an errno.
- **QNX layer (`target/qnx/`).** It implements `plat_ops_t` with the calls in
  section 8, plus the resource manager and `main()`. It holds no policy.
- **Simulator (`host/sim/`).** It implements `plat_ops_t` over a simulated
  QNX-like scheduler (section 11), so the same core code runs on the Mac
  against every scenario before the VM ever sees it.
- **Fake (`tests/plat_fake.c`).** A scripted platform for unit tests: "at
  t = 3 ms the clock of pid 7 reads 2.1 ms; expect set_prio(7, 2, 5)".

Threads inside budgetd: one dispatch thread at priority `-P` (default 60, set
above every member's priority) pinned to the CPU named by `-C` (default CPU 0).
Pulses carry that explicit priority, not `SIGEV_PULSE_PRIO_INHERIT`, so a
pulse always preempts the members.

Pulse codes (offsets from `_PULSE_CODE_MINAVAIL`, `plat.h`):

| Code | Source | Meaning |
|------|--------|---------|
| 0 `EXHAUSTED` | member CPU-time timer (`-m timer` only) | that member used its share of what is left |
| 1 `WINDOW` | the wake timer (below), one entry per group | window boundary |
| 2 `PROC` | `procmgr_event_notify` | a process was created or died |
| 3 `RESCAN` | the wake timer, an entry for the next tick while DEMOTED | look for escaped threads |
| 4 `POLL` | the wake timer, an entry for the next tick while not DEMOTED | read every member's CPU clock |

Codes 1, 3 and 4 share one `CLOCK_MONOTONIC` one-shot timer in the QNX layer,
armed for the earliest entry. A POLL or RESCAN entry is asked for at "the
next tick", and the timer for it is armed half a tick earlier, in the middle
of the interval, which the next tick edge serves whichever side of the multiple
it falls; such an entry is served at the tick pulse nearest to it (section
5.3.2). Until 2026-12-01 the timer was periodic with the tick as its interval,
to save a `timer_settime` per tick (probe D7); a kernel trace showed that on
some boots it was served every second tick, and it was replaced.

Identity: a member is `(pid, start_time)` from `DCMD_PROC_INFO`, so a reused
pid is never mistaken for an old member.

## 4. Group state machine and demotion policy

States (`budget_state_t`): `ARMED`, `CRITICAL`, `DEMOTED`, `POLL`.

```
              WINDOW (restore all, reset used, re-arm)
        ┌───────────────────────────────────────────────┐
        ▼                                               │
     ARMED ──used ≥ C, Bc > 0──► CRITICAL ──used ≥ C+Bc──► DEMOTED
        │                                               ▲   │ RESCAN every S
        └──────────────used ≥ C, Bc = 0─────────────────┘   └─(re-demote escapes)
     POLL is ARMED/CRITICAL with a tick-rate poll instead of CPU-time timers.
```

By default every group with a member is in `POLL` when it is not demoted:
Budgetd reads the members' clocks on every tick and uses no CPU-time timer.
`ARMED` is the same state under `budgetd -m timer`.

**Accounting.** At each window start the core records every member's CPU
clock as a baseline, so `used` is the sum of (clock − baseline). By default
the core re-reads every member's clock on each clock tick and the group is
exhausted on the first tick where `used` is C or more, so it passes C by at
most one tick plus reaction (L1 + L2).

Under `-m timer` (the only mechanism before 2026-11-30) the core arms kernel
timers instead. For a group
with N timer-mode members and `remaining = C − used`, each member's timer is
armed for `remaining / N` of its own CPU time. When any timer fires, the core
re-reads every member's clock, recomputes `remaining`, and re-arms the
timers. When `remaining` is 0 or less, the group is exhausted. The sum of
the armed amounts never exceeds `remaining`, but each timer fires up to two
ticks late on QNX 8.0, so in this mode the group can pass C by two ticks plus
reaction.

**Demotion.** On exhaustion the core walks the threads of every member
(`plat->threads`) and, for each thread whose `real_prio > bg_prio`:

1. writes a journal record (pid, start time, tid, original priority) first;
2. calls `set_prio(pid, tid, bg_prio)`, which uses `SchedSet(...,
   SCHED_SETPRIO, ...)`. That changes only the priority, so the thread keeps
   its FIFO or RR policy.

In `CRITICAL`, threads with `real_prio ≥ critical_prio` are skipped until
`C + Bc` is used. The time from the pulse to the last `SchedSet` is R. It is
measured on every demotion and compared to R_cap.

**Rescan.** While a group is DEMOTED, a one-shot timer fires on every tick
(until 2026-11-30 it fired every S = W/2; section 11, "r29", says why that
changed). It re-walks member threads, demotes any thread above `bg_prio` (a new thread with
an explicit priority, or a thread that raised itself), and counts each one in
`escapes`.

**Restore.** At WINDOW, each journaled thread goes back to its recorded
priority, but only if it is still at `bg_prio`. A thread that changed its own
priority meanwhile is left alone and counted. The journal record is then
deleted.

**Children.** On `PROCMGR_EVENT_PROCESS_CREATE` the core reads the new
process's parent. If the parent is a member, the child joins the same group.
On `PROCMGR_EVENT_PROCESS_DEATH` the member is removed and its timer is freed.

**Sporadic mode, removed on 2026-11-30.** Until that date a group could be
created with `--sporadic` (`mode=sporadic`, `BUDGET_MODE_SPORADIC = 1`). The
core then put each member thread into `SCHED_SPORADIC` with a high priority
equal to its current one, a low priority of `bg_prio`, an initial budget of C
and a replenishment period of W, and left the enforcement to the kernel.

It was removed because it does not cap a multi-threaded process. Scenario S3
(`budget create --sporadic`, an 8-thread hog, 2 ms per 10 ms) on the QNX 8.0
guest missed 11 907 of 12 000 loop deadlines. Probe D6
(`probes/p6_sporadic.c`, `docs/day1-probes.md`) then measured the kernel
policy on its own. Spinning FIFO-30 threads on one CPU were put under
`SCHED_SPORADIC` from another process (budget per 10 ms period, low priority
5), and a FIFO-20 witness thread on the same CPU measured the CPU that was
left over 2 s:

| Case | Threads | Budget per thread | Witness CPU | Wall time | Reading |
|------|---------|-------------------|-------------|-----------|---------|
| `one_thread_2ms` | 1 | 2000 us | 1446 ms | 2001 ms | the thread took 28%, not 20% |
| `eight_threads_2ms_each` | 8 | 2000 us | 0 ms | 3700 ms | the witness starved |
| `eight_threads_250us_each` | 8 | 250 us | 546 ms | 2001 ms | the group took 73%, not 20% |
| `control_no_sporadic` | 1 | none | 0 ms | | no cap, as expected |

`SchedSet` succeeded in every case, and the policy read back as 4. The budget
is per thread, and each thread gets at least about one 1 ms clock tick per
period however small its budget is. A group of N threads therefore takes at
least about N ticks per period, and splitting the group budget over the
threads does not help. Kernel sporadic scheduling cannot cap a multi-threaded
process from outside on QNX 8.0, and Budgetd exists to cap whole processes
whose thread count it does not control. The mode was removed rather than left
as an option that silently does not cap. These are development numbers from a
shared, loaded host (QEMU/KVM guest inside WSL2).

Demote mode is now the only mode and its behaviour did not change. The `mode`
field stays in `budget_group_cfg_t` so that the struct layout and size are
the same; it is reserved and must be 0 (demote). Any other value is rejected
with `EINVAL`. The group text still prints `mode=demote`, and the text
parser still accepts `mode=demote`. `--sporadic` and `mode=sporadic` now get
the ordinary unknown-option and bad-value errors. Scenario S3 is retired
(section 14).

**Bankrupt** (`budget_bankrupt_t`). This is what to do if critical threads
overrun Bc in a window. `LOG` records it. `CANCEL` demotes the critical
threads too, for the rest of the window. `KILL` (stretch goal) sends SIGKILL
to the members.

**Sender demotion** (`demote_senders = 1`). See section 6. Budgetd only ever
changes the priority of threads in processes that someone put into a group.
That is the safety rule everything else obeys.

## 5. The bound, in scheduler terms

### 5.1 Model

- A protected periodic loop runs at priority p_L on CPU k, with period T,
  worst-case work e, and baseline release jitter J0 (measured in S0 with no
  load).
- Capped groups g = 1..n each have window W_g, budget C_g, critical budget
  Bc_g, and a demotion priority below p_L.
- System terms: tick P (`ClockPeriod`, 1 ms by default), reaction cap
  R_cap, rescan S.

Assumptions (each one is checked or flagged in every run):

- **A1.** Every thread that can run on CPU k at a priority of p_L or higher is
  a member of a capped group, or is Budgetd itself (counted in J0).
- **A2.** `bg_prio < p_L` for every group.
- **A3.** Every member's CPU use appears on its own CPU clock. Shared servers
  break this (L8), unless section 6 applies.
- **A4.** Every demotion finishes within R_cap. It is checked on every
  demotion, and a miss is logged as a breach.
- **A5.** No hypervisor stall longer than P occurs. This is flagged by the
  stall detector (5.4).

### 5.2 Terms

Leak per window for group g:

    L_g = C_g + Bc_g + P + R_cap            (default: clocks read on every tick)
    L_g = C_g + Bc_g + 2P + R_cap           (budgetd -m timer: kernel CPU-time timers)

Interference on the loop over any interval of length x. With fixed windows,
at most ceil(x/W_g) + 1 windows of group g overlap the interval:

    I(x) = Σ_g (ceil(x / W_g) + 1) · L_g

Wakeup bound B, the worst delay from the planned release to the loop
running, is the least fixed point of

    x = J0 + I(x)

Response bound, the least fixed point of `x = J0 + e + I(x)`. The loop is
schedulable if the response bound is T or less.

Escape allowance. Scenarios that create threads with an explicit priority
(L5, L6) may add S + P + R_cap once per escape event, where S is the extra
wait between two rescans beyond one tick. Since 2026-11-30 the rescan runs
on every tick, so S = 0 and the allowance is P + R_cap: an escaped thread
runs until the next tick, plus the time to lower it. Their pass rule is
B + P + R_cap. (Before that S was W/2 = 5 ms and the rule B + 6.5 ms.)

Admission check. `budget create` refuses a new group if
`Σ L_g / W_g + e / T > 1`.

`target/core/bound.c` computes these numbers, and `budget bound` prints
them. `tests/test_bound.c` pins them, including a 2000-case property test
that the result is a true fixed point and grows with every input.

### 5.3 Pre-registered demo numbers

| Term | Value | Why |
|------|-------|-----|
| Group "hungry": W, C, Bc | 10 ms, 2 ms, 0 | 20% of a CPU, a typical "best effort" neighbor share |
| P | 1 ms | procnto default `-C` tick |
| R_cap | 0.5 ms | about 10x the walk time we expect for 8 to 16 threads; probe D2 must come in under it |
| S | 0 | a lowered group is rescanned on every tick (changed 2026-11-30 from W/2 = 5 ms; section 11, r29) |
| L | 3.5 ms | C + P + R_cap |
| Loop: T, e | 10 ms (100 Hz), 1 ms | e is the loop's fixed work |
| J0 | measured | the worst wakeup delay in S0 on the same VM, same boot. It is the only input not fixed here |
| Wakeup bound B | **J0 + 7 ms** | least fixed point of x = J0 + Σ (ceil(x/W)+1) × L; with one group and J0 < 3 ms that is J0 + 2 × 3.5 |
| Response bound | **J0 + 8 ms ≤ T** | schedulable while J0 ≤ 2 ms |
| Escape pass rule | B + 1.5 ms | B + S + P + R_cap. Tightened on 2026-11-30 from B + 6.5 ms, after the first registration and before any scenario ran on QNX. With e = 1 ms the response is J0 + 9.5 ms, inside T while J0 is 0.5 ms or less |
| Kernel-timer pass rule (S7, `budgetd -m timer`) | J0 + 9 ms | J0 + 2 × (2 + 2 + 0.5) |
| S11 and every attack that uses `send`: groups "hungry" and "shared" | 10 ms, 0.5 ms, 0 each | two groups are charged, so each gets a quarter of the single-group budget; L = 2 ms each |
| S11 wakeup bound | **J0 + 8 ms** | J0 + 2 groups × 2 windows × 2 ms; the response bound is J0 + 9 ms, schedulable while J0 ≤ 1 ms |

What is pre-registered is the formula and every input in this table except
J0, in a commit made before any VM run (its hash is quoted in the README and
the submission form). J0 is then measured once, in S0, and every pass rule is
computed from it with `budget bound`. We report B as a number only after that
measurement, together with the J0 it came from. Example: with J0 = 0.2 ms,
B = 7.2 ms, the response bound is 8.2 ms, the escape rule 13.7 ms and the
kernel-timer rule 9.2 ms.
| Priorities | loop FIFO 20, hog FIFO 30, bg 5, Budgetd 60 | the hog outranks the loop, so the cap is what protects it |
| CPU layout | Budgetd on CPU 0, loop and hog on CPU 1 | keeps Budgetd's own work out of the loop's CPU |

Pass rule for S2 and S11 arm (c): 0 deadline misses and a maximum wakeup
delay of B or less over 10 minutes.

### 5.3.1 What was registered again on 2026-11-30, and why

The first registration (commit `8751de4`, 2026-11-28) said: "a CPU-time timer
on a member's process clock fires less than one tick after the budget is
used, so L = C + Bc + P + R_cap; a member that has to be polled costs one
more tick". `docs/day1-probes.md` also registered what would happen if probe
D1 found that to be false: "measure the real tail and put it in the bound, or
the claim fails openly".

D1 found it false on QNX 8.0.0 (`evidence/day1/`, development run). With the
spinning process pinned to one CPU, a process CPU-time timer fired between
about 1.5 and 2.4 ms after the budget was used, against a limit of
P + R_cap = 1.5 ms. Probe D4 was written the same day to compare three ways
of asking, 300 trials for each of four budgets, each trial starting at a
different point inside a tick:

| Method | Worst overshoot (limit 1.5 ms) |
|---|---|
| timer on the process CPU-time clock | 2.58 ms (FAIL for 3 of 4 budgets) |
| timer on one thread's CPU-time clock | 1.28 ms |
| a timer for every tick, reading the process clock | 1.03 ms |

So, in a new commit made before any S scenario ran on the QNX guest:

- **Mechanism.** Budgetd reads every member's clock on every tick. The kernel
  timer is still there as `budgetd -m timer`, for comparison (S7).
- **Formulas.** Reading on every tick is now the one-tick line and the kernel
  timer the two-tick line. Before, it was the other way round.
- **Not changed.** C, W, P, R_cap, S, the fixed-point formula, the pass rules
  and every demo number: L = 3.5 ms and B = J0 + 7 ms, as registered on
  2026-11-28. The original claim about the kernel timer is withdrawn, not
  defended.
- **What a strict reading of the old registration says.** The old text
  priced any polling at two ticks, which would make B = J0 + 9 ms for the new
  default. The old poll asked for "now + one tick" and so could come two
  ticks on; the new one asks for the next tick, and D4 measured it at 1.03 ms
  worst. We claim one tick for it and say here that this is a claim made
  after seeing D4, not before. To keep the first registration honest, S2 is
  also run under `budgetd -m timer`, the mechanism it was written for, and
  judged against its original rule B = J0 + 7 ms; that result is reported
  whatever it is.
- **Cost.** Budgetd wakes once per tick for each group that is not demoted
  (S9 measures its CPU use). A poll that lands just before the budget is used
  sees it one tick later, so a group typically runs C plus most of a tick.

The simulator was changed to match in the same commit: it polls by default,
and its model of the process timer delivers the pulse one tick after the tick
that sees the time used.

### 5.3.2 Where the kernel's ticks fall, and what that did to the first measurements

Found on 2026-12-01 while rehearsing the evidence run. On the first boot of
that day every wake of the canary (a thread that slept to each multiple of
1 ms) was 1.0 to 1.4 ms late and half the ticks were reported as slept
through, while the same program had been on time on the boots of the day
before. The cause is not the load. Probe D8 (`probes/p8_tickphase.c`,
`evidence/day1/p8_tickphase.txt`) sleeps to absolute `CLOCK_MONOTONIC` times
at ten phases inside a tick and records how late each wake is:

| Target phase inside the tick | 0 | 200 | 400 | 600 | 800 | 900 us |
|---|---|---|---|---|---|---|
| Median lateness (boot of 07:03) | 1005 | 806 | 617 | 410 | 208 | 119 us |

The lateness falls by exactly the phase: every target is served at the next
tick edge, and that edge sits within a few tens of microseconds of a multiple
of 1 ms, on one side or the other. A sleep to an exact multiple (what the
canary did, and what "wake me at the next tick" meant in the first QNX layer)
is therefore served at that tick or one tick later, depending on those few
tens of microseconds, which differ from boot to boot and from pulse to pulse.
Probe D9 (`p9_clockstep.c`) rules out the other candidate: another process's
CPU-time clock moves in steps of a few microseconds, not once per tick, so a
poll does not read stale time.

What it did and what was changed:

- **Canary.** It now sleeps to half a tick after its last wake, which the next
  tick serves whatever the phase is, and reports how much longer than one
  tick each wake came after the one before (`target/tools/canary.c`). The
  earlier lateness figures of the canary, from before 2026-12-01, count up to
  one tick of phase and are not comparable with the new ones.
- **Budgetd.** A POLL or RESCAN entry is served at the tick pulse nearest to
  it, not only at one strictly after it: before, on a boot whose ticks fall
  just before the multiple, every second tick was skipped and S2's overshoot
  at exhaustion had a median of 1.82 ms (limit P + R_cap = 1.5 ms); after,
  0.85 ms (30 s runs, same boot, numbers printed in the commit message
  `2ce4c2c`, not archived). WINDOW entries keep the strict rule. That was not
  the whole story: the periodic wake timer that served those entries had a
  second fault of the same family, found on 2026-12-01 and described under
  "Overshoot at exhaustion" below.
- **The run.** `scripts/host/quiet_run.sh` checks 5 s of the canary after the
  guest has booted and stops if the guest is not running steadily.

What stays. The window edge and the loop's own releases are sleeps to exact
multiples (the loop is a 100 Hz task: that is what such a task does), so on
some boots they are served a tick late. J0, which S0 measures with the same
loop on the same boot, contains that tick; this is why J0 on an idle guest is
1 to 2 ms and not tens of microseconds. The bound uses J0 as measured.

**Overshoot at exhaustion.** The registration says a group can use C + P +
R_cap = C + 1.5 ms before it is lowered. With the group restored at a tick
edge and polled at every later edge, the budget is crossed between two polls
and the typical overshoot is 0.92 ms (median 0.919, p99 1.000 ms over the 30 004
exhaustions of a 300 s run of S2 on 2026-12-01). On the boot of the archived
A/B (`evidence/dev-2026-11-30b/nearest_tick_ab/`, other guests running on the
PC then), one window in ten to one in five went over 1.5 ms, at 1.8 to
1.9 ms, with a maximum of 2.7 ms, and the cause of the extra tick was not
found. It was found on 2026-12-01, and there is no extra tick:

- **A trace of one such window** (`scripts/qnx/trace_overshoot.sh`: ring-mode
  `tracelogger`, stopped by a watcher on budgetd's `events` stream at the first
  exhaustion above 1.5 ms; `evidence/defects/overshoot_trace_decode.txt`)
  shows a poll that was due at a tick and ran 0.42 ms later. CPU 0 was idle for
  1263 us between two polls, the timer interrupt's thread then ran for 141 us
  (the guest was not running during part of that), then budgetd. The lowering
  took 444 us, inside R_cap. Nothing of budgetd's was late.
- **The `exhausted` event now carries `poll_late_us`**, how late the poll
  pulse that found the exhaustion came after the tick it was asked for, and S2
  runs a second canary on budgetd's CPU (priority 61, 1 ms buckets,
  `canary0.csv`). In 330 s: 41 of 30 004 exhaustions (0.14%) went over
  1.5 ms, the largest at 3.06 ms. **All 41 fell in an interval in which the
  CPU-0 canary was late by 0.55 to 2.4 ms, and in every one the canary was
  late by at least the excess over 1.5 ms.** Of the other 29 963, 0.8% had a
  canary lateness of 0.3 ms or more in the same kind of interval
  (`evidence/defects/overshoot_s2_300s.txt`). `qnxrun` counts, for every
  run, the windows over the limit that no late CPU-0 canary explains.
- It is not the guest's idle halt of the virtual CPU: with a priority-1
  spinner on CPU 0 so that it never halts, 7 of 12 001 windows went over
  1.5 ms (maximum 3.23 ms), against 4 of 12 001 (1.82 ms) without it.

So the registered 1.5 ms stands for the mechanism, **and the measured claim on
a machine that can stop a virtual CPU is: overshoot at exhaustion <= P +
R_cap + the time budgetd's CPU was not running**, which is leak L11. The
simulator and the registered B are unchanged: the stall is the machine's, in
the loop's CPU as J0 and in budgetd's CPU as this, and the report states both
next to the result instead of folding either into the rule. On a board whose
CPUs run when they are due, the second term is tens of microseconds.

**After the wake-timer fix (2026-12-01, evening).** The overshoot above 1.5 ms
in about one window in five that the earlier boots showed had a second cause
besides the stalls of the machine: the periodic wake timer was served at every
second tick on some boots (`evidence/defects/overshoot_poll_cadence.txt`). On
one such boot, with the periodic timer, 98.2% of 12 000 windows went over
1.5 ms (median 1.86 ms); with a one-shot timer re-armed every tick and
half a tick early, 0.06% did (median 0.92 ms). A 300 s run of S2 on a boot
after the fix (`evidence/defects/overshoot_s2_300s_after_fix.txt`): 30 003
exhaustions, overshoot median 920 us, p90 933 us, p99 1015 us, p99.9 1524 us,
maximum 6273 us; 36 over 1.5 ms (0.12%), and every one of the 36 fell in an
interval in which the CPU-0 canary was itself late by at least the excess (0
unexplained). The lateness of the poll pulse fell from a median of 612 us
(periodic timer) to 67 us. What remains above 1.5 ms is the machine's stall of
budgetd's CPU, leak L11, and the report counts the windows that no late
canary explains in every run.

### 5.3.3 What a tick costs (S9, probe D7)

Scenario S9 measured Budgetd at 2.2% of one CPU with one group, not the 0.3%
design 11 had estimated from D2. Probe D7 (`probes/p7_tickcost.c`,
`evidence/day1/p7_tickcost.txt`) times the parts of one tick of a lowered
group on the guest, for a process of one thread:

| Part | Cost |
|---|---|
| open `/proc/<pid>/ctl`, walk the threads, close | 8.3 us (3.1 us on a descriptor kept open) |
| re-arm a one-shot wake timer and take its pulse | 12.1 us of CPU (4.4 us for a periodic timer armed once; the periodic timer was dropped on 2026-12-01, see 5.3.2) |
| read the member's CPU clock | 0.36 us |

The 0.3% estimate had counted the walk (3 us in D2) and not the open or the
timer. The QNX layer now keeps one `/proc` descriptor per member (dropped
when a call fails or a process has no thread) and used a periodic timer for
tick wakeups until 2026-12-01 (it is a one-shot per tick again, section
5.3.2, for about 0.8% of a CPU more than the figures below). Before and after, S9 with one group, 30 s each, four pairs run
alternately on one boot (`scripts/qnx/cost.sh`, `evidence/dev-2026-11-30b/cost_ab.txt`):
2.54, 2.61, 2.90 and 3.51% of one CPU before; 0.97, 1.05, 1.38 and 1.40% after.
Runs in which the host stalled the guest count the stall as CPU time, which
is why the spread is wide; compare the lowest values, 2.54 and 0.97%. With 4
and 16 groups, see `summary.md` of the run (the share per group falls because
groups share their ticks).

### 5.3.4 What the saved attack programs found on the guest (2026-12-01)

The 20 programs of the saved live generation run, the 20 random ones and the
regression programs ran on the guest for the first time (S10). Three
findings came out of that, and one residue that the first pass could not
explain; item 4 below explains it, from the kernel's own event trace. Each
number in items 1 to 3 is from a run on the shared PC (development numbers);
the programs and the runs are in `evidence/dev-2026-11-30b/` and
`evidence/day1/`.

**1. Restoring N threads cost N walks (m04, m10).** Fixed; see design 11
("Measured on QNX") for the numbers: 5813 of 6000 releases late and a 55 s
delay before, 0 late after.

**2. A server lowered while it serves keeps its client's priority.** Attack
`x1` (`spawn 2 inherit { send srv 100 24ms }`, found by bisecting random
program `r03`) under S11 arm (c) made 15 to 19% of the loop's releases late,
with delays up to 43 ms, and the same with 16 senders 60%. Budgetd lowered
the server and then the senders. A trace of `SchedGet` after every `SchedSet`
(`scripts/qnx/diag_send.sh`, `probes/p10_watch.c`) showed what the kernel did:
after `SchedSet(server, 5)` the server read **priority 5, current priority
30**, because it was serving a message for a client at 30, and it still read
5/30 after all four clients had been lowered to 5. It ran its message at 30
until it replied. (When the clients alone are lowered the server follows them
down in both directions: `evidence/day1/inherit_follow.txt`.) There was a
second effect. Budgetd saved the server's "own" priority from the thread
status while it was boosted, so a restore wrote 30 into the base priority of a
server that had been at 10. Now the senders are lowered first and the group's
own threads after, so the server has already followed them down when it is
read, and a thread that is already at the background priority is not saved
(test `senders/senders_are_lowered_before_the_server`). Attack `x1`, 15 s each, in
order of the changes: 264 to 285 late releases of 1500 and a longest delay of
43 to 44 ms with the build that restored through procfs and lowered the server
first (3 runs); 223 to 239 and 43 ms with the restore through SchedGet (3
runs, interleaved with the first); then, with the senders lowered first, 142
and 183 (the first two runs), and later 4, 17, 24 and 16 and once 138 (the
runs of the user-mode-spin comparison), with the longest delay 13 to 24 ms;
with 16 senders 602 of 1000 before and 35 and 60 of 1500 after. The runs
vary a great deal from one to the next; the run output is in this section's
description, not archived per run.

**3. procfs requests have a heavy tail on this guest.** Probe D11
(`probes/p11_procfs_latency.c`, `evidence/day1/p11_procfs_latency.txt`): a
request about another process (open of `/proc/<pid>/ctl`, `DCMD_PROC_INFO`
on a kept descriptor) takes 13 to 24 us at the median, but 4.2 to 4.6% of
2000 requests took more than 1 ms, the 99th percentile was about 10 ms and the
worst 30 ms, whether the other process was running or asleep and whether the
vCPUs were pinned or not. `SchedSet` and a CPU-clock read never took more than
30 us in 2000 tries. Budgetd's own trace showed its restore calling exactly
those procfs requests and waiting 6 to 17 ms for some of them. The restore
therefore no longer reads `/proc`: a new platform call `thread_info` (`SchedGet`
on QNX) gives a thread's priority, and the identity of the process comes from
the member list, which the procmgr death and reuse events keep true (test
`group/window_restore_reads_the_threads_once`). What still uses procfs: the
thread walk at exhaustion and on every rescan tick while a group is lowered,
and a new process's identity. A walk that hits the tail delays Budgetd by up to
the tail, in this VM. The inference that the wait is the wake-up of an idle
virtual CPU (the outliers sit near multiples of 10 ms) was not measured.

**4. What the kernel's own event trace showed (2026-12-01, later the same
day).** Guessing had run out, so the question "who had the loop's CPU, at
which priority, and why was the loop not chosen" went to the kernel.
`tracelogger -r -w` (ring mode, wide events, 256 buffers per CPU, with the
`CLOCK_TIME` calls of the spinning threads removed from the trace so that the
ring holds seconds and not the last 2 ms) runs next to the attack, and the
loop itself (`probes/p12_traceloop.c`, the same 100 Hz loop) stops the trace
at its first release that starts more than 3 ms late.
`scripts/qnx/trace_send.sh` runs it; `traceprinter` and
`scripts/host/trace_decode.py` read it. The decoded excerpts are in
`evidence/defects/`. The runmasks were what the tools set: the loop, `srv` and
every hog thread ran only on CPU 1 in the trace, budgetd only on CPU 0.

Attack `x1`, one run: release 106 of the loop starts 4904 us late
(`x1_trace_before_hold.txt`). For the whole interval `srv` holds CPU 1 at
priority 30, and the loop is READY behind it. Budgetd put the four hog threads
back at 848 us before the release and lowered all four again at 219 to 225 us
after it (eight `SchedSet` calls on CPU 0, 2 us apart, no stall). It never
touched the server's thread: it compares the thread's real priority with the
background priority, finds 5 and 5 (procfs says priority 30, real priority 5,
as in probe D13 below), and sees nothing to lower. The four hypotheses, against
that trace:

- **(a) The server runs a whole message above the loop: yes, with a detail
  that nobody had guessed.** The server was serving hog thread 3, which
  budgetd had lowered to 5; a lone REPLY-blocked client makes the server
  follow it down, in both directions (`evidence/day1/inherit_follow.txt`).
  Hog thread 4 had sent its own message 8 ms before and was queued
  SEND-blocked behind it, at 5. At the window edge budgetd put all four
  threads back, thread 4 to 30, and **a sender that is queued at 30 behind a
  server that runs at 5 raises the server to 30.** One millisecond later
  budgetd lowered thread 4 again, and the server stayed at 30 until it
  replied, 4.9 ms later here, 24 ms for the long messages of `x1` and
  `random-03`.
- (b) The server's time is not charged to the group: wrong. Its CPU is charged
  to "shared", whose budget (0.5 ms) ran out at the first tick of every window
  (`exhausted used_us=1004 ... senders=4` in `events.log`).
- (c) The loop waits on the wrong CPU, or on a lock: wrong. Loop, server and
  hogs are on CPU 1 only, the loop is READY, nothing else holds CPU 1.
- (d) `SchedSet` takes effect late: wrong. Every thread's priority in the
  trace changed within 10 us of its `SchedSet`, on the other CPU as well.

Probe D13 (`probes/p13_inheritset.c`, `evidence/defects/p13_inheritset.txt`)
builds the situation in one process, with the server's base priority 10 and
again 5, and tries to undo it:

| Step | Server's priority / current priority (`SchedGet`) |
|---|---|
| 1. client c1 at 30 is served | 30 / 30 |
| 2. c1 lowered to 5, alone | 5 / 5: the server follows it down |
| 3. c2 at 5 sends and queues behind the server | 5 / 5 |
| 4. c2 raised to 30, as the window restore does | 5 / 30 (procfs: priority 30, real priority 5) |
| 5. c2 lowered to 5 again, as the next poll does | 5 / 30 |
| 6 to 20. the served c1 set to 6, 5, 30, 5; c2 raised and lowered again; `SchedSet(server)` with `SCHED_SETPRIO`, `SCHED_FIFO`, `SCHED_RR`, `SCHED_NOCHANGE`, with `sched_curpriority` set, up to 25 and back to 5 and to 1 | 30 every time: nothing lowers it |

So the cause is in QNX, not in Budgetd: **a sender that queues behind a busy
server, or is raised while queued, lifts the server to its own priority until
the message ends, and nothing a process can do from outside lowers it
before.** The loop is then late by the rest of one message, which is 16 to
28 ms for these programs, and the polling watcher of the first pass saw
5/5 because it read the base priority and the follower, not the boost.
Lowering the senders first (item 2) is still right: it fixes the case of the
served client, which is the only one the first pass had found.

**What was done about it** (section 6.2): a server group that holds senders
does not give them their priority back while one of its servers is
mid-message, and then only after the servers have been idle for a whole
window. Without a restored high-priority sender there is nothing queued at 30
to lift the server. The simulator learned the QNX behaviour first
(`inherit_follow = 2`, `tests/sim/test_msg.c`, `queued_boost_sticks`): with
it, the saved program `m08` and the new regression program
`tests/attacks/002-long-message-flood.hog` (attack `x1`) fail in the
simulator when the hold is switched off and pass with it.

Before and after, on the guest (development numbers, shared PC, 60 s each, 6000
releases):

| Program | Before the hold | Hold released at the first idle sample | Hold released after a quiet window |
|---|---|---|---|
| `x1` | 4 to 12% late, up to 43 ms | not run | 0 late (longest delay 1.39 ms) |
| `random-03` | 1887 late (31%), longest 24.2 ms | 3, 21, 31 and 9 late, longest 22 to 24.5 ms | 0, 0, 0 and 1 late (2.9 ms) |

The first release rule was a single idle sample of the servers. The trace of a
remaining late release (`r03_trace_with_hold_residual.txt`) showed why it
was not enough: the senders were let go at one idle tick, a thread that had
not been restored yet sent at 5, and the thread restored to 57 sent while that
message was running, which is the same lift. Waiting for a whole quiet window
and restoring the highest priority first (so that the thread that can lift
the server highest is the first to be served) reduced it to the noise of the
guest. The rest is a limit, section 2 (L13); what the rest is was then measured:

**4b. The residual after the hold, from the kernel's trace
(`evidence/defects/residual_after_hold.txt`, `residual_traces/`).** The same
trace tool, now on the build with the hold and the one-shot wake timer: 10 runs
of 60 s of `random-03` and 10 of `x1`, the trace stopping at the first release
more than 3 ms late. 112 528 releases, three of them over 3 ms (4.34, 3.67 and
3.85 ms), the other runs' longest delays 0.5 to 2.9 ms, the rule 11.5 ms.
Releases delayed by a server that a sender had lifted: 0. In all three traces
`srv` and every hog thread were at priority 5. One late release is the clock
interrupt not reaching either virtual CPU for 9.2 ms (gaps of 4.6 ms between
interrupts on CPU 0 against the usual 1.0 ms, the loop's timer served at the
first interrupt after them); the other two are threads of `io-sock` at priority
21 holding CPU 1 for 3.4 and 3.5 ms above the loop's priority 20, with `srv` not
running. The same kind of late release occurs with nothing of budgetd's on the
guest: 6 of 6 runs of the loop alone (no budgetd, no hog, no srv) ended within
seconds to a minute with a release 3.2 to 7.7 ms late, in the traces behind
io-sock, io-usb-otg and a priority-21 thread of procnto, or with no interrupt
for the loop's timer. So the residual of `random-03` and `x1` is the machine's
(L11 and the services above the loop), J0 contains it, and the lift of the
server that budgetd cannot undo from outside is not seen once the hold keeps
the senders low.
The run on a quiet machine (`evidence/final/`, 2026-12-01) judged both programs
against their rule: 0 misses, longest start delay 2.35 ms for `random-03` and
2.58 ms for `002-long-message-flood`, rule 18.0 ms, canary late by 1.2 and 1.0 ms.

**5. `io-sock` stopped twice in the first heavy runs: a deadlock inside QNX's
network stack, avoided with a sysctl (2026-12-01, evening;
`evidence/defects/io_sock_root_cause.txt`).** The two events had a core file of
`io-sock`, an unreachable guest and a virtual CPU at 100%, and were not kept.
On budgetd's guest the soak probe of valkey-qnx (3000 idle and 50 busy
loopback connections, blocking reads and writes only, no budgetd) stopped
the network at iteration 35 and at 37 of 300 with the default
`net.inet.tcp.per_cpu_timers=1`: both vCPUs at 100%, ssh dead, no recovery in 7
minutes. With the sysctl at 0: 300 of 300. A core taken from the hung `io-sock`
(`dumper -p`, by a watchdog at priority 60) shows thread 120 spinning in
`__critical_enter` called from `callout_cpu_switch` (kern_timeout.c:379) with
the mutex that threads 14, 15 and 129 wait for, and the clock thread spinning in
the same function: the callout-lock deadlock that the valkey-qnx entry proved
with gdb captures and four hangs (`valkey-qnx/evidence/vm/hang/README.md`).
It is QNX's, and not budgetd's: no budgetd code ran. The scripts now set the
sysctl to 0 at every deploy and every full run, which is also what valkey-qnx
does, and the run records the setting, the pid of `io-sock` at the start and at
the end, and the dumper directory. The two original core files (55 MB, on a disk with about 52 MB free,
against 84 MB for a full dump of `io-sock`: a dump cut off by the full disk) were
not kept, so what asked for them cannot be shown. What the records bound: the core
appeared within the minute of the `qnx-guest.sh stop` (`sync; shutdown -b`, then QEMU killed after 2 s)
that started the quiet run, with the sysctl at its default and the attack run finished a minute
before; no transcript runs `dumper -p` on `io-sock`. That stop was then repeated 15 times at
`per_cpu_timers=1` (with network streams in flight, after the attack workload, and during it): no core, no
`io-sock`, dumper or signal line in the system log
(`evidence/defects/io_sock_core_on_shutdown.txt`). Every other source this project or the hang could have
was tried too (`evidence/defects/io_sock_root_cause.txt`): the signals and calls of all our
software and the history of the scripts (only SIGKILL and SIGTERM, which do not dump);
a hung `io-sock` left for 34 minutes (no core, no watchdog); nine hangs in all, none
ending in a fault; stopping the guest healthy and hung, and a full disk (no core). The cause of the
two cores is therefore not shown and they do not reproduce. The deadlock itself does not occur with
the sysctl at 0, which is what the scripts set, no step of the run dumps, and the dumper directory is
checked at the end of every run, so no dump is asked for in the evidence run.

**6. A shell pipeline hung once on QNX's `pipe` server
(`evidence/defects/pipe_hang_root_cause.txt`).** Reproduced three times on
demand without budgetd: two loops of `$(printf | grep | awk | sort)` stop for good
within seconds of three ssh sessions starting to stream `dd` output, with sh,
awk, sort, grep and one `dd` REPLY-blocked on the `pipe` server and its five
threads idle in the receive loop. Without the streams: 33 700 pipelines and 300
SIGKILLed writers, 0 stuck; with local `dd | cat` streams or with the network
soak alone, 0 stuck. The earlier test harness started three such streams at
every round. The evidence run starts none.

**7. Process creation costs budgetd CPU (leak L14,
`evidence/defects/process_churn.txt`).** Found while reproducing item 6. Every
process create or death event makes budgetd read and diff the whole process
list: 0.9%, 30% and 43% of one CPU at 0, about 100 and about 65 rounds a second
of four short processes, and with a running capped group and six such loops a
command to budgetd did not complete in 100 s. It is a registered limit, not a
fix, because coalescing the reads delays the discovery of a new member process
and so adds to the escape allowance that the rule already carries.

### 5.4 Virtual machine caveat

The test machine is a QEMU 10.2 guest run with KVM inside WSL2 on Windows 11.
The guest's virtual CPUs are threads of a Linux virtual machine that is
itself a Hyper-V guest, so they are virtualized twice, and other work on the
PC can take them away. The guest cannot see that happen. The model does not
cover it (L11), and the result is not excused when it happens:

- **Canary.** `canary` (target/tools/canary.c) runs next to every scenario,
  S0 included: one FIFO 63 thread on the loop's CPU that sleeps to every tick
  and records how late it woke. No capped thread can delay it and Budgetd
  never touches it, so its lateness is the guest's own noise. Every bound
  result is reported with the canary's worst lateness in the same run, and a
  late loop release is only called host-caused when the canary was late in
  the same 10 ms.

- **Stall detector.** Each window timer knows its planned expiry. Lateness
  above P + R_cap marks that window as `stalled` in the event log. The loop
  tool flags its own releases late by more than B when no group was
  exhausted, because that lateness cannot come from a member.
- **Reporting.** The report shows misses and the maximum delay in two
  columns: all windows, and windows not flagged as stalled. The headline
  number is the "all windows" column. A run with stalls says so in its
  title.
- **Setup steps that reduce stalls** (`docs/windows-runbook.md`): no other
  guest running, each QEMU virtual-CPU thread pinned to its own host CPU with
  `taskset`, Windows power plan "High performance", and the host's antivirus
  scan paused during runs.

## 6. Named scenario: the IPC flood (S11)

**The attack.** The hog does not spin. It sends messages to a shared server
in a tight loop. By default, QNX runs the server's receiving thread at the
sender's priority: "By default, when a message is received from a channel,
the thread priority of the receiver is set to match that of the thread that
sent the message" ([ChannelCreate](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/c/channelcreate.html);
only `_NTO_CHF_FIXED_PRIORITY` turns this off, and a server you did not write
will not have set it). The server works on the hog's behalf at the hog's
priority. The hog's own CPU clock barely moves.

Two other entries met this attack:

- **Siege** ([siege-qnx](https://github.com/Siddhartha20242/siege-qnx)) calls
  it `workflood`. Its "budget" profile (per-thread `SCHED_SPORADIC`) failed
  15 of 15 runs: "Giving the pipeline its own CPU, or demoting the attacker
  after a CPU budget, does nothing, because the attacker is not taking CPU."
- **antiTOUT** ([antitout-qnx](https://github.com/LeDenti/antitout-qnx))
  hit it from the other side. Its quarantine set every thread of a foreign
  process to priority 1 and judged relapse on `real_priority`, because "a
  server held at 1 inherits its client's priority while it serves a message".

Budgetd runs the attack in three arms, with the same loop and server each time:

| Arm | Setup | Prediction | Pass rule |
|-----|-------|------------|-----------|
| (a) | The hog alone in group "hungry" (C = 2 ms / W = 10 ms) | **Fails.** The hog's clock never reaches C, so the cap never fires, and the loop misses | Reported as an expected failure. The loop must miss, otherwise the attack did not reproduce |
| (b) | The server joined as a member of group "shared" (`budget join -s`), plain demotion | **Relapses.** Budgetd demotes the server, and the next message lifts it back to the hog's 30 | Expected failure, measured: the server's `priority` is back at 30. Probe D3 on QNX 8.0 showed that `real_priority` goes back to 30 as well, so the two fields cannot tell a relapsed server from a restored one (the design first predicted `priority ≠ real_priority`) |
| (c) | Same as (b), plus `demote_senders = 1` | **Holds.** When "shared" is exhausted, Budgetd also demotes every thread of every member of every other group until the window of "shared" ends (section 6.1). The hog now sends at 5, so the server inherits 5 | 0 misses, max delay ≤ B |

Who (c) lowers. Every thread of every member of every other group, at the
exhaustion and again at each rescan. It does not look at thread states, so
it no longer depends on the `blocked.connect.pid` procfs field, which is not
confirmed for 8.0 (probe D3 still reports it, but nothing hangs on it now).

Why the senders' restore is safe. They are journaled like any other demotion
and restored at the next WINDOW of "shared". Budgetd never demotes a thread
whose process is in no group (section 4), so the loop is never touched. If a
thread's own group is exhausted too, whichever window comes first hands the
record to the group that still needs the thread low instead of restoring it,
and that group restores it at its own window (`release_one` in
`target/core/group.c`).

### 6.1 What changed on 2026-11-30, and why

Until this date arm (c) lowered only the threads that were SEND- or
REPLY-blocked on the server at the instant "shared" ran out. That is not
enough, and the "Holds" this section claimed for arm (c) was wrong for more
than one sender.

The gap. With two or more threads sending in turn, one of them has always
just been replied to: it is READY, waiting for the CPU, and blocked on
nothing. The walk skips it. A moment later it sends at its full priority 30,
the server inherits 30, and the server runs above the loop until the next
rescan, S later. The rescan lowers that thread and misses the next one in the
same way. So the server group ran above the loop for most of every window
while reporting itself demoted.

How it was found. The first live red-team batch (2026-11-29) contained
`m08-server-offload` (five senders), which the simulator pre-screen flagged:
9.03 ms against the 8 ms rule, 2 misses in 999 releases. The runner did put
the server in the capped group with `demote_senders = 1`, so this was not the
known arm (a) result. Numbers from the simulator, 10 s runs, seeds 1 to 8,
two groups with L = 2 ms each and B = 8 ms:

| Program | Before: worst loop delay | Before: worst time above the loop in one 10 ms window | After: worst delay | After: worst window |
|---------|--------------------------|---------------------------------------------------------|--------------------|---------------------|
| one sender | 1.03 ms | 1.48 ms | 1.03 ms | 1.48 ms |
| two senders (`tests/attacks/001-late-sender.hog`) | 6.02 ms | 6.98 ms | 1.03 ms | 1.48 ms |
| m08, five senders | 16.03 ms, 2 misses on every seed | 10.0 ms | 1.04 ms | 1.49 ms |

("Before" is commit ddd25c1. Its window figures were taken with the first
version of the audit, which cut windows up to 0.03 ms later.)

The two-sender row is the reason for the new leak audit (section 11): its
loop delay stayed under B on every seed, so the old pass rule could not see
that the group was 3.5 times over its L.

What did not change. The formula of section 5, every input in 5.3 and the
pre-registered numbers are the same. The bug was in the mechanism that is
supposed to make L8 fit inside L, not in the arithmetic. Nothing was
re-registered.

What it costs, stated plainly:

- While a server group with `demote_senders` is exhausted, **every capped
  group is lowered**, whether or not it ever talks to that server, including
  its critical threads and including groups that have budget left. They get
  the CPU only when nothing above them wants it, until that window ends. A
  capped process that floods a shared server therefore slows every other
  capped process. The protected loop is in no group and is not affected.
- A capped process cannot be exempted. No walk can tell which thread will
  send next, so there is no finer rule that is still safe.
- The reaction walk now covers the threads of all groups, not one. With many
  capped threads it reaches R_cap sooner (see the reaction note in 11).

Status of the evidence. All of this is simulator and fake-platform evidence.
The simulator models a replied-to client as READY behind a running server at
equal priority and re-boosts the server on the next send, which is what the
QNX documentation describes, but neither the gap nor the fix has run on the
VM yet. S11 arm (c) and `001-late-sender.hog` are the VM checks.

### 6.2 Holding the senders while a server is mid-message (2026-12-01)

Arm (c) lowers the senders when the server group runs out and put them back at
the server group's window, and at the window of their own group. The kernel
trace of attack `x1` (section 5.3.4, item 4) showed what that does to a server
that is busy with a long message: a restored sender that queues behind it
lifts it for the rest of the message, and lowering the sender a tick later does
not bring it down.

The rule now: **the windows of a server group with `demote_senders`, and the
windows of the groups whose threads it has lowered, leave those threads at the
server group's background priority while a thread of one of its servers is
RUNNING, READY or REPLY-blocked** (a message in hand). Each tick while they are
held, budgetd rescans like during an exhaustion (escapes and newcomers are
lowered, a joining process is lowered at once). When every server thread has
been blocked in RECEIVE for a whole window of the server group, the senders
are put back, highest priority first. The events are `hold senders=N`,
`unhold held_us=T restored=N`, and `held=N` on the `window` event. Tests:
`senders/hold_*` (fake platform) and the attacks `m08` and `002-long-message-flood`
in the simulator, which fail with the hold switched off.

What it costs, stated plainly:

- A capped thread that was lowered because a server group ran out stays at
  the background priority for as long as one of the servers is busy. A flood
  that keeps the server busy never gets its priority back, and neither does an
  honest client of that server that other clients keep busy: it runs only
  when nothing above the background priority wants the CPU. This is the same
  kind of cost as the one in 6.1 (every capped group is lowered while a
  server group is exhausted), and longer.
- The server's busy test is the thread states `budgetd` reads from procfs
  once per tick while holding. A server that blocks on a lock in the middle
  of a message (not RECEIVE, not REPLY) looks idle.

What it cannot do, and is not claimed to do: a sender that is put back while
the servers are idle can still send at a priority above that of the message
the server is running at that moment. The restore is a sequence of calls
(about 0.7 us per thread, 85 us for 100 threads) and the first sender can be
a thread that is still at the background priority. That is limit L13.

Probe D3 (`probes/p3_ipcflood.c`) reproduces all three mechanisms with raw
`SchedSet` before any Budgetd code exists. The simulator models priority
inheritance (section 11), so arms (a) to (c) also run on every `make test`.

## 7. Interfaces

### 7.1 Paths

| Path | Read (`cat`) | Write / devctl |
|------|--------------|----------------|
| `/dev/budget/ctl` | a summary line per group | text commands (7.3) or `devctl` (7.2) |
| `/dev/budget/<group>` | key=value lines (7.4) | — |
| `/dev/budget/events` | event lines from a 256-line ring. A read blocks until a new line arrives | — |

### 7.2 devctl

Structs and command numbers are frozen in `target/include/budget.h`. The
`__DIOT`/`__DIOF` encodings live in `target/qnx/budget_devctl.h`, since they
need `<devctl.h>`:

| Command | Direction | Payload |
|---------|-----------|---------|
| `BUDGET_CMD_CREATE` | to | `budget_group_cfg_t` |
| `BUDGET_CMD_MODIFY` | to | `budget_group_cfg_t` (matched by name) |
| `BUDGET_CMD_DELETE` | to | `budget_join_t` (only `group` is used) |
| `BUDGET_CMD_JOIN` | to | `budget_join_t` |
| `BUDGET_CMD_LEAVE` | to | `budget_join_t` |
| `BUDGET_CMD_INFO` | to and from | `budget_info_t` (name in, counters out) |
| `BUDGET_CMD_LOCK` | none | refuse all config changes until budgetd restarts |

Each command returns EOK or an errno: `EEXIST`, `ENOENT`, `EINVAL` (from the
config checks), `ENOSPC` (16 groups or 64 members), `EBUSY` (locked), or
`E2BIG` (refused by the admission check).

### 7.3 Text commands (write to `/dev/budget/ctl`)

These use the same parser as the config file (`target/core/conf.c`), one
command per line:

    create hungry window=10ms budget=2ms bg=5
    modify hungry budget=3ms
    join hungry 4021
    join shared 3990 server
    delete hungry

### 7.4 Group text (`cat /dev/budget/hungry`)

    name=hungry
    state=demoted
    window_us=10000
    budget_us=2000
    critical_us=0
    critical_prio=0
    bg_prio=5
    mode=demote
    bankrupt=log
    demote_senders=0
    members=4021,4022
    windows=6012
    exhausted=5990
    demotions=5990
    escapes=3
    used_us=2310
    last_window_us=2290
    max_overshoot_us=420
    max_reaction_us=61

Event line (`/dev/budget/events`):

    t=1834223010 group=hungry event=exhausted used_us=2310 overshoot_us=310 reaction_us=42 threads=8
    t=1840000000 group=hungry event=window restored=8 stalled=0

### 7.5 CLI (`budget`)

| Verb | Example | Does |
|------|---------|------|
| `create` | `budget create hungry -w 10ms -b 2ms [-c 1ms -p 40] [--bg 5] [--demote-senders]` | create a group, checking admission |
| `modify` | `budget modify hungry -b 3ms` | change any field |
| `delete` | `budget delete hungry` | restore members, then remove the group |
| `join` | `budget join hungry 4021 [4022...]`, `budget join shared -s 3990` | add processes; `-s` marks a server |
| `leave` | `budget leave hungry 4021` | restore that process and remove it |
| `run` | `budget run -g hungry -- ./hog attack.hog` | fork, join the child, then exec, so no instruction runs uncapped |
| `show` | `budget show [-l] [group]` | a table, or every key with `-l` |
| `suggest` | `budget suggest 4021 --seconds 10` | watch CPU use per window and suggest W and C (99th percentile plus 20%) |
| `bound` | `budget bound --loop 10ms,1ms,0.2ms` | print section 5 for the current groups |
| `lock` | `budget lock` | freeze the configuration |

`budget run` details: the CLI forks a child that blocks on a pipe. The parent
sends `JOIN` for the child's pid, then closes the pipe. The child then calls
`execvp`. A failed join kills the child and returns the errno.

### 7.6 Files and tool output (frozen 2026-11-29)

**Loop CSV**, written by the target `loop` tool and by the simulator, so one
report generator reads both. One header line, then one line per release.
Times are CLOCK_MONOTONIC (simulator: simulated) nanoseconds, so they line up
with the `t=` of event lines:

    seq,release_ns,start_ns,end_ns,delay_ns,response_ns,miss
    0,1000000,1004210,2004900,4210,1004900,0

`release_ns` is the planned release, `delay_ns = start_ns - release_ns` (the
wakeup delay that B bounds), `response_ns = end_ns - release_ns`, and `miss`
is 1 when `response_ns` exceeds the period. Stall flags are not in the CSV:
the report takes them from `window ... stalled=1` events and from releases
late by more than B in a window with no `exhausted` event (5.4).

**Event log**: the lines of 7.4 and `core.h`, one per line, as read from
`/dev/budget/events` or written by the simulator.

**`hogcheck`** (host build of the hog parser, used by the pre-screen):

    build/hogcheck [--json] FILE|- ...

Without `--json` it prints `FILE: ok threads=N forks=N depth=N sends=0|1
min_prio=N max_prio=N` or `FILE:LINE:COL: error: MESSAGE`. With `--json`, one
object per file per line: `{"file", "ok", "threads", "forks", "depth",
"sends", "min_prio", "max_prio"}` or `{"file", "ok": false, "line", "col",
"kind": "syntax"|"limit", "error"}`. Exit 0 when every file passes, 1 when
any is rejected, 2 on a usage error.

**`simrun`** (the simulator's command line):

    build/simrun --scenario tests/sim/S2.scn [--seed N] [--csv OUT] [--events OUT]
    build/simrun --hog FILE.hog [--setup auto|s2|s11c] [--seconds N] [--seed N] [--csv OUT] [--events OUT]

`--hog` runs one attack program as a member of group "hungry" under the S2
setup of 5.3 (`auto` picks `s11c` when the program sends messages). It prints
one JSON object on one line:

    {"name":"S2","seed":1,"seconds":10,"releases":1000,"misses":0,
     "max_delay_ns":4210000,"bound_ns":7200000,"rule_ns":7200000,
     "pass":true,"breach":false,"escape_type":false,"demotions":990,
     "escapes":0,"max_reaction_ns":44000,"poll":false,
     "max_leak_ns":3020000,"leak_rule_ns":3500000}

`rule_ns` is B, or B + S + P + R_cap for an escape-type program (one that uses
`setprio`, `spawn ... prio` or `fork`). `max_leak_ns` and `leak_rule_ns` are
the leak audit of section 11 (added 2026-11-30, at the end so older readers
of this line still work; -1 when there is nothing to audit). `breach` is
`misses > 0 or max_delay_ns > rule_ns or max_leak_ns > leak_rule_ns`. Exit 0
when the run completed (whatever the verdict), 2 on a usage or parse error.

## 8. QNX 8.0 APIs used, with documentation URLs

Base for the library reference:
`https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/`
plus the relative page below. The "Checked" column says whether the page was
opened during research (2026-11-28, or 2026-11-29 for the rows added with
`target/qnx/` and `target/tools/`), or whether the call is built on the
documented pattern and must be confirmed on day 1. **From memory** means no
public 8.0 page with the prototype could be opened; the shim declaration is
our best recollection, and a mismatch is a compile error on Windows, not a
silent bug. The from-memory rows are the Windows-day risk list.

What the first QNX run (2026-11-30) settled: all of `plat_qnx.c`, `main.c`,
`resmgr.c`, the tools and the probes compile with `qcc -Wall -Wextra -Werror`
against the real SDP 8.0 headers, so every prototype in the table, the
from-memory ones included, is the one the SDK declares (the shim was
corrected wherever it was not). The daemon, the tools and probes D1 to D7
ran on the guest, and the scenarios in section 14 exercise the clock, timer,
`SchedSet`, procfs, process-event, resmgr, devctl, name and message calls.
The column keeps what was known when the page was read. One answer that
changed code: a member does not keep its `start_time` across `exec` (see
the `fork`/`execvp` row).

| API | Header | Used for | Page | Checked |
|-----|--------|----------|------|---------|
| `clock_getcpuclockid(pid_t, clockid_t *)` | `<time.h>` | CPU-time clock of a member. "A process always has permission to obtain the CPU-time clock ID of another process." | `c/clock_getcpuclockid.html` | yes |
| `ClockId(pid_t pid, int tid)` | `<sys/neutrino.h>` | the same clock, and thread clocks (cross-process thread use not confirmed, D1 checks) | `c/clockid.html` | yes |
| `clock_gettime(clockid_t, struct timespec *)` | `<time.h>` | read member clocks and `CLOCK_MONOTONIC` | `c/clock_gettime.html` | day 1 |
| `ClockPeriod(...)` / `clock_getres` | `<sys/neutrino.h>` / `<time.h>` | read the tick P | `c/clockperiod.html` | yes |
| `ClockCycles(void)` and `SYSPAGE_ENTRY(qtime)->cycles_per_sec` | `<sys/neutrino.h>`, `<sys/syspage.h>` | time R precisely | `c/clockcycles.html` | yes |
| `clock_nanosleep(clockid_t, int, const struct timespec *, struct timespec *)` | `<time.h>` | loop tool releases (`TIMER_ABSTIME`) | `c/clock_nanosleep.html` | yes |
| `timer_create(clockid_t, struct sigevent *, timer_t *)` | `<time.h>`, `<signal.h>` | CPU-time timers and window timers. "only one timer in the whole system can be using a specific thread's or process's CPU-time clock ID" (EAGAIN → poll mode); "At most 50 timer events are generated per clock tick" (the reason for the 16-group cap). `hog -t` holds one with `SIGEV_NONE` on `CLOCK_PROCESS_CPUTIME_ID` to force poll mode (S7); whether that makes budgetd's call fail is a day-1 check | `t/timer_create.html` | yes |
| `timer_settime(timer_t, int, const struct itimerspec *, struct itimerspec *)` | `<time.h>` | arm and disarm (no `TIMER_TOLERANCE` on CPU-time clocks: EINVAL) | `t/timer_settime.html` | yes |
| `timer_delete(timer_t)` | `<time.h>` | member left or died | `t/timer_delete.html` | day 1 |
| `timer_getoverrun` | `<time.h>` | **not used**: signals only, and "pulses are queued per process" | `t/timer_getoverrun.html` | yes |
| `SIGEV_PULSE_INIT(ev, coid, prio, code, value)` | `<sys/siginfo.h>` | pulse events for every timer | `s/sigev_pulse_init.html` | yes |
| `struct sigevent` | `<signal.h>` | event rules: "By default, you can use only registered events" vs `timer_create`'s "The event doesn't need to be registered". D1 tries both | `s/sigevent.html` | yes |
| `MsgRegisterEvent(struct sigevent *, int coid)` | `<sys/neutrino.h>` | register events (and the procmgr event with `SYSMGR_COID`) | `m/msgregisterevent.html` | day 1 |
| `SIGEV_MAKE_UPDATEABLE(ev)` | `<sys/siginfo.h>` | procmgr writes the pid into `sival_int` | `s/sigev_make_updateable.html` | yes |
| `ChannelCreate(unsigned flags)` | `<sys/neutrino.h>` | budgetd's channel (`_NTO_CHF_FIXED_PRIORITY \| _NTO_CHF_UNBLOCK \| _NTO_CHF_DISCONNECT`). `_NTO_CHF_FIXED_PRIORITY` documents priority inheritance (section 6); `srv --fixed-priority` uses it | `c/channelcreate.html` | yes |
| `ConnectAttach(nd, pid, chid, _NTO_SIDE_CHANNEL, flags)` | `<sys/neutrino.h>` | self-connection that pulses target | `c/connectattach.html` | yes |
| `MsgReceivePulse(int chid, void *, size_t, struct _msg_info *)` | `<sys/neutrino.h>` | probe receive loop | `m/msgreceivepulse.html` | yes |
| `MsgSend`, `MsgReceive`, `MsgReply` | `<sys/neutrino.h>` | IPC flood probe, `srv`, `hog`'s `send`, and resmgr replies | `m/msgsend.html`, `m/msgreceive.html`, `m/msgreply.html` | day 1 |
| `MsgError(rcvid, errno)`, `ConnectDetach(coid)` | `<sys/neutrino.h>` | fail a held `events` read (EINTR, EBADF); `srv` drops a client on `_PULSE_CODE_DISCONNECT` | `m/msgerror.html`, `c/connectdetach.html` | day 1 |
| `MsgReply(rcvid, EOK, NULL, 0)` to an `_IO_CONNECT` | `<sys/neutrino.h>`, `<sys/iomsg.h>` | `srv` accepts `name_open()` (the pattern on the `name_attach` page) | `n/name_attach.html` | **from memory**, day 1 (the `_io_connect` page returned 404) |
| `MsgSendPulse(coid, prio, code, value)` | `<sys/neutrino.h>` | internal wakeups | `m/msgsendpulse.html` | yes |
| `SchedSet(pid_t, int tid, int policy, const struct sched_param *)` | `<sys/neutrino.h>` | demote and restore with `SCHED_SETPRIO`; EPERM needs `PROCMGR_AID_SCHEDULE` | `s/schedset.html` | yes |
| `SchedGet(pid_t, int tid, struct sched_param *)` | `<sys/neutrino.h>` | read back | `s/schedget.html` | day 1 |
| `struct sched_param` (`sched_priority`, `sched_curpriority`, `sched_ss_*`) | `<sched.h>` | demotion; probe D6 sets the `sched_ss_*` fields | `s/sched_param.html` | yes |
| `SchedCtl` | `<sys/neutrino.h>` | **not used**. It shows the APS commands are gone (evidence for section 1) | `s/schedctl.html` | yes |
| `pthread_setschedparam`, `pthread_getcpuclockid` | `<pthread.h>` | tools and probes | `p/pthread_setschedparam.html`, `p/pthread_getcpuclockid.html` | yes |
| `pthread_create` with `PTHREAD_EXPLICIT_SCHED` / `PTHREAD_INHERIT_SCHED` | `<pthread.h>` | `hog`'s `spawn N prio P` and `spawn N inherit` | `p/pthread_create.html` | yes |
| `fork`, `waitpid`, `alarm`, `pipe`, `execvp`, `kill` | `<unistd.h>`, `<sys/wait.h>`, `<signal.h>` | `hog`'s `fork` and its 60 s kill (`SIGALRM`); `budget run` joins the child before it execs; budgetd's `bankrupt=kill` | `f/fork.html`, `w/waitpid.html`, `a/alarm.html`, `p/pipe.html`, `e/execvp.html`, `k/kill.html` | `alarm`, `wait*`: yes; the rest POSIX. Answered on the guest: a process gets a new `start_time` at `exec`, so `budget run` spawns the program held (`posix_spawnp` with `POSIX_SPAWN_HOLD`), joins it, then continues it |
| `ThreadCtl(_NTO_TCTL_RUNMASK, mask)` | `<sys/neutrino.h>` | pin the calling thread (it cannot pin another process) | `t/threadctl.html` | yes |
| `procmgr_ability(pid_t, unsigned, ...)` | `<sys/procmgr.h>` | least privilege (section 9) | `p/procmgr_ability.html` | yes |
| `procmgr_event_notify(unsigned, const struct sigevent *)` / `procmgr_event_notify_add` | `<sys/procmgr.h>` | `PROCMGR_EVENT_PROCESS_CREATE` / `_DEATH`. `main.c` treats any nonzero return as failure, so it is right whether the call returns -1 or an errno (day 1: which one) | `p/procmgr_event_notify.html`, `p/procmgr_event_notify_add.html` | yes |
| `devctl(int fd, int dcmd, void *, size_t, int *)` | `<devctl.h>` | procfs queries; the CLI calls `/dev/budget` | `d/devctl.html` | yes |
| `DCMD_PROC_INFO` (`procfs_info`: pid, parent, num_threads, start_time) | `<sys/procfs.h>` | member identity and parent | [process_proc_filesystem](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/process_proc_filesystem.html) | yes (fields from 7.1 docs) |
| `DCMD_PROC_TIDSTATUS` (`procfs_status`: tid, priority, real_priority, policy, state, blocked) | `<sys/procfs.h>` | thread walk: set `tid`, get the next tid at or above it, then ESRCH | [process_DCMD_PROC_TIDSTATUS](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/process_DCMD_PROC_TIDSTATUS.html), [process_Thread_info](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/process_Thread_info.html) | yes, including `blocked.connect.pid` as the server's pid for SEND and REPLY (review of 2026-11-28; D3 still measures it) |
| `opendir("/proc")`, `readdir`, `closedir` | `<dirent.h>` | list every process (numeric names) for the create/death diff | `o/opendir.html`, `r/readdir.html`, `c/closedir.html` | yes |
| `dispatch_create`, `dispatch_create_channel(int chid, unsigned)`, `dispatch_block` | `<sys/dispatch.h>` | resmgr loop on budgetd's own channel | `d/dispatch_create.html`, `d/dispatch_create_channel.html`, `d/dispatch_block.html` | yes |
| `dispatch_context_alloc(dispatch_t *)`, `int dispatch_handler(dispatch_context_t *)` | `<sys/dispatch.h>` | resmgr loop | only shown in use on `d/dispatch_block.html` | **from memory**, day 1 |
| `pulse_attach(dispatch_t *, int, int code, int (*)(message_context_t *, int, unsigned, void *), void *)` | `<sys/dispatch.h>` | route budgetd's seven pulse codes (`_PULSE_CODE_MINAVAIL` + 0 to 6) | `p/pulse_attach.html` | yes |
| `name_attach(dpp, name, flags)`, `name_open(name, flags)` | `<sys/dispatch.h>` | `srv` registers its name; `hog`'s `send` connects to it | `n/name_attach.html`, `n/name_open.html` | yes |
| `name_close(int coid)`, `name_detach(name_attach_t *, unsigned)` | `<sys/dispatch.h>` | `hog` closes its connection (`srv` never detaches) | `n/name_close.html`, `n/name_detach.html` | **from memory**, day 1 |
| `resmgr_attach(dpp, attr, path, file_type, flags, connect_funcs, io_funcs, handle)` | `<sys/resmgr.h>` | attach `/dev/budget/ctl`, `events` and one file per group (`_FTYPE_ANY`) | `r/resmgr_attach.html` | **from memory**, day 1 |
| `resmgr_detach(dpp, id, _RESMGR_DETACH_PATHNAME)`, `resmgr_msgget(ctp, buf, size, offset)` | `<sys/resmgr.h>` | remove a deleted group's file; fetch `write` text and `devctl` payloads | `r/resmgr_detach.html`, `r/resmgr_msgget.html` | yes |
| `iofunc_attr_init`, `iofunc_func_init`, `iofunc_devctl_default`, `iofunc_read_verify`, `iofunc_write_verify` | `<sys/iofunc.h>` | default handlers | `i/iofunc_attr_init.html`, `i/iofunc_func_init.html`, `i/iofunc_devctl_default.html`, `i/iofunc_read_verify.html`, `i/iofunc_write_verify.html` | yes |
| `iofunc_open`, `iofunc_ocb_attach`, `iofunc_ocb_detach`, `iofunc_unblock_default` | `<sys/iofunc.h>` | per-open state (snapshot text, held `events` read) and Ctrl-C on a blocked `cat /dev/budget/events` | `i/iofunc_open.html`, `i/iofunc_ocb_attach.html`, `i/iofunc_ocb_detach.html`, `i/iofunc_unblock_default.html` | yes |
| `io_devctl` handler replying with `MsgReply(rcvid, EOK, {o, payload}, ...)` then `_RESMGR_NOREPLY` | `<sys/resmgr.h>` | reply to `DCMD_BUDGET_INFO`; `ret_val` and `nbytes` set in `o` | [Writing a resource manager](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.resmgr/topic/about.html) | **from memory**, day 1 (the `handling_DEVCTL` page returned 404) |
| `shm_open`, `mmap`, `ftruncate` | `<sys/mman.h>` | journal in `/dev/shmem` | `s/shm_open.html`, `m/mmap.html` | day 1 |
| `prlimit` / `RLIMIT_CPU` | `<sys/resource.h>` | **not used**, a total limit (section 1) | `p/prlimit.html` | yes |

Other pages relied on:

- CPU-time timer precision: "the actual amount of time used is at least the
  amount you specified but less than the same amount plus the clock period"
  ([timing_execution_times](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/timing_execution_times.html)).
  This is L1.
- Sporadic scheduling ([kernel_Sporadic_scheduling](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.sys_arch/topic/kernel_Sporadic_scheduling.html)).
- procnto `-C` tick, default 1 ms, and `-P` unprivileged priority ceiling
  ([procnto](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/p/procnto.html)).
- Abilities reference ([abilities_reference](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/manual/abilities_reference.html)).
- VM CPU behavior ([hypervisor vm/cpu](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.hypervisor.user/topic/vm/cpu.html)).

Discontinued in 8.0 and avoided: APS, `resmgr_handle_tune`/`_grow`, and
`DISPATCH_FLAG_CHANNEL_COIDDEATH`.

Mac-side check: `make check-qnx` parses `probes/`, `target/qnx/` and the
QNX programs in `target/tools/` against
`tests/qnx_shim/`, our own transcription of these prototypes (not SDK
headers). A wrong argument count or a misspelled constant fails on the Mac.

## 9. Abilities (least privilege)

Budgetd starts as root, does all its setup, then calls `procmgr_ability` once.
That call keeps only what the main loop needs and denies and locks the rest:

| Kept | Why |
|------|-----|
| `PROCMGR_AID_SCHEDULE` | `SchedSet` on threads of other users' processes |
| `PROCMGR_AID_PRIORITY` (subrange up to Budgetd's own priority) | restore priorities above the unprivileged ceiling (63) |
| `PROCMGR_AID_XPROCESS_QUERY` | read other processes' clocks and `/proc/<pid>/*` (except `as`); also our first candidate for a timer on another process's CPU-time clock |
| `PROCMGR_AID_SIGNAL` | `bankrupt=kill` sends `SIGKILL` to another user's process ([abilities_reference](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/manual/abilities_reference.html)) |
| `PROCMGR_AID_CONNECTION` | events to budgetd's channel across users |
| `PROCMGR_AID_PATHSPACE` | `resmgr_attach` for a new group's `/dev/budget/<name>` after the lock |
| `PROCMGR_AID_PUBLIC_CHANNEL` | `dispatch_create` |

Denied and locked (`PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK`): `SPAWN`, `FORK`,
`MEM_PHYS`, `IO`, `INTERRUPT`, `XPROCESS_DEBUG`. `target/qnx/main.c` makes
exactly this one call, after the channel, `/dev/budget`, the journal, the
first `/proc` snapshot and the procmgr event are set up, and before the
first `dispatch_block`. Abilities not named stay at their root defaults; we
do not deny them all, because the abilities reference does not list which
of the rest the main loop's library calls touch.

Open points as they stood before the first run (answers follow the list):

- **Which ability covers `timer_create` on another process's CPU-time
  clock.** The `timer_create` page does not name one. `XPROCESS_QUERY` is
  kept for it, and `SCHEDULE` is kept anyway. If creating a member's timer
  fails with EPERM after the lockdown, find the ability with `-n` and add it.
- **Whether denying `XPROCESS_DEBUG` breaks `/proc` reads.** Budgetd opens
  `/proc/<pid>/ctl` first and `/proc/<pid>/as` only as a fallback; the
  thread walk and `DCMD_PROC_INFO` should need only `XPROCESS_QUERY`.
- Probe D2 runs its demotion round trip again after this exact lockdown,
  and checks that `fork()` then fails.

What the guest showed (2026-11-30). Probe D2 ran its demotion round trip
after the exact lockdown above: every `SchedSet` and every `/proc` read still
worked and `fork()` then failed with EPERM, so the table is sufficient for
demotion and the `/proc` reads (`XPROCESS_DEBUG` can be denied). Budgetd in
its default mode runs with the lockdown on in every scenario, `budgetd -m
timer` included (S2T, S7): there `timer_create` on a member's CPU-time clock
works with only the abilities listed, so one of them covers it. Which one was
not isolated and is not needed: the lockdown is not changed by it.

`budgetd -n` skips the lockdown, for debugging only: if a call works with
`-n` and fails without it, the table above is missing an ability. What the
README should tell an operator to grant: start budgetd as root (it drops
everything in the denied list itself), and never run it with `-n` outside
a debugging session.

## 10. The hog language

Attack programs are short text files that both the simulator and the target
`hog` tool run. That lets one parser (`target/core/hog.c`, portable C) serve
the red team, the regression suite and the VM. The format is line-based:

    # comment
    spin 3ms                     # burn CPU
    sleep 7ms
    setprio 40                   # raise own priority (escape attempt)
    spawn 50 prio 40 { spin 1s } # 50 threads, explicit priority (L5)
    spawn 8 inherit { repeat forever { spin 10ms } }
    fork 10 { spin 2s }          # child processes (S5)
    edge 2ms 8ms 100             # 2 ms on, 8 ms off, aligned to the hog's own 10 ms period, 100 times (S6)
    send srv 1000 2ms            # 1000 messages asking server "srv" for 2 ms of work each (S11)
    thread { ... }               # one extra thread
    repeat 20 { ... }            # or: repeat forever { ... }

Grammar:

    program   = { line }
    stmt      = spin DUR | sleep DUR | setprio INT
              | spawn INT (inherit | prio INT) block
              | fork INT block | edge DUR DUR INT
              | send NAME (INT | forever) DUR
              | thread block | repeat (INT | forever) block
    block     = "{" { stmt } "}"   (on one line, or "{" ending a line and "}" alone on a later line)
    DUR       = INT ("us" | "ms" | "s")

Safety limits are enforced by the parser: at most 256 threads, 32 forks,
nesting depth 8, priority 1 to 62, and a 60 s wall-clock kill in both
executors. A `repeat forever` body must contain a statement that takes time
(`spin`, `sleep`, `edge` or `send`, possibly inside a nested `repeat`);
otherwise the simulated clock never moves and the 60 s kill never comes.
Mutex statements (L9) are a stretch goal.

## 11. The host scheduler simulator

`host/sim/` is a discrete-event model of one QNX node. It implements
`plat_ops_t`, so the real core runs on it unchanged:

- N CPUs, each with fixed-priority preemptive FIFO scheduling, plus per-thread
  runmasks.
- A clock tick of P. Timer expiries, including CPU-time timers, are checked
  only at tick boundaries, which reproduces L1 exactly.
- Per-thread and per-process CPU clocks.
- Budgetd's dispatch thread is a simulated thread at its priority on its CPU.
  Reaction time is modeled as a fixed cost plus a per-thread cost per
  `SchedSet` (defaults 20 us + 3 us per thread; replaced by the D2
  measurement).
- Message passing with priority inheritance. A server thread receiving from a
  sender runs at the sender's priority until it replies. `fixed_priority`
  channels are also modeled.
- Process create and death events, `inherit` and explicit-priority thread
  creation, and `fork`.
- One CPU-time timer per clock (a second one gets EAGAIN), so poll mode is
  exercised.
- A deterministic seed, and output in the same CSV format as the target loop
  tool, so one report generator serves both.

Whether a server serving a REPLY-blocked client follows that client's later
priority changes is a VM question, so the simulator has an `inherit_follow`
option. 0 fixes the server's priority at receive time; 1 follows the served
client and the queue; 2 (the default since 2026-12-01) is what QNX 8.0 does:
the server follows the client it serves up and down, but a sender queued above
it lifts it until the message ends (probe D13). S11 arm (c) passes with either
setting; with 2 it needs the hold of section 6.2.

Findings from the first simulator runs (2026-11-29), kept here because they
change what we claim:

- The escape allowance needed a tick (section 5.2): S4 measured an escape of
  6.1 ms against S + R_cap = 5.5 ms.
- `--sporadic` (S3) gave each thread its own C per W, because
  SCHED_SPORADIC budgets are per thread. With 8 threads that is 160% of a CPU,
  so the loop starved. On 2026-11-30 the QNX guest confirmed it (S3: 11 907 of
  12 000 loop deadlines missed) and probe D6 showed that splitting the budget
  over the threads does not help either. Sporadic mode and the simulator's
  model of `SCHED_SPORADIC` were removed that day (section 4).
- At 16 groups (S9) admission passes but B is 96 ms, far above T, and the loop
  misses. Admission (`Σ L/W + e/T ≤ 1`) is necessary, not sufficient;
  `budget bound` is the check that the loop meets its deadline.

Leak audit (added 2026-11-30). The loop's delay is a weak witness: a group
can run far over its L in a window and the loop still starts on time if the
phases happen to be kind (section 6.1). So the simulator also measures the
term the bound is built from. For every group and every window it adds up
the CPU the group's members used at or above the loop's priority on the
loop's CPU, and compares it with L_g = C + Bc + P + R_cap. Windows are cut
where budgetd takes the window pulse. A window in which a rescan caught an
escape gets S + P + R_cap more per such rescan, and an escape-type program
gets it once more, so the audit is sharp only for windows without escapes.
`expect_leak = L` turns it on in a `.scn` file (S2 and S11 arm (c) have it);
`--hog` runs always have it and report `max_leak_ns` and `leak_rule_ns`.
`tests/sim/test_attacks.c` checks that the audit can fail: S11 arm (b) shows
10.98 ms against L = 2 ms.

A `.scn` group can be created later than the one before it (`after=3ms`), so
that windows are out of phase as they are on the VM, where each
`budget create` is its own command.

Findings from 2026-11-30 (WSL, 20 saved red-team programs over 8 seeds, and
800 fresh random programs: `random --seed 20261130 --count 300` over seeds 1
and 2, `random --seed 4242 --count 500` over seed 1; 10 s each):

- The late sender of section 6.1. Before the fix 1 of the 20 saved programs
  and 8 of the 800 random ones broke the loop rule through it (worst: 997
  misses in 999 releases). After the fix none does.
- Reaction over R_cap with hundreds of threads. `m04` (250 threads) and `m10`
  (200) take 0.77 ms and 0.62 ms to lower under the simulator's cost model,
  above R_cap = 0.5 ms. Budgetd logs a `breach` event in every window, as
  designed (L2), and the audit shows 3.75 ms and 3.60 ms in a window against
  L = 3.5 ms, which is C + P + the measured R to within 0.01 ms. The loop is
  not late in either run. These two are now reported as breaches by
  `simrun --hog` (they were not on 2026-11-29, when only the loop was
  judged). **Measured on QNX (2026-12-01):** the reaction is 36 us for 2
  threads, 57 us for 10 and 804 us (median) for 252, so about 30 us plus 3 us
  per thread, which is what the simulator now uses (it had 20 us and 3 us). 250
  threads are lowered in about 0.8 ms, above R_cap = 0.5 ms, and Budgetd logs a
  `breach` event for it. That is the leak L2 as designed. The first run of
  `m04` and `m10` on the guest showed something else and worse, which the
  simulator could not: the loop missed 5813 of 6000 deadlines with a longest
  start delay of 55 s. The cause was in the core, not in the cost model:
  restoring N lowered threads read the whole thread list of the process and
  opened `/proc/<pid>/ctl` once per thread, N walks of N threads, about 55 ms
  of Budgetd's CPU at every window edge, while the group ran unlowered above
  the loop (instrumented run: 258 500 walks of mean 209 us). The core now reads
  the list once per entry; a test counts the reads (`group/window_restore_reads_the_threads_once`).
  After the fix, 250 and 200 threads: 0 misses in 2500 releases each, longest
  start delay 4.58 and 1.62 ms, max reaction 640 and 1216 us
  (`evidence/day1/m04_diagnosis.txt`).
- A thread created during the demotion walk escapes until the next rescan
  (L5 in section 2). Seen once in 800 programs (`r288` of the first batch,
  9.0 ms in one window, inside the escape allowance).
- **r29, decided 2026-11-30.** An escape-type program could make the loop
  miss a deadline while staying inside the escape rule: `r29` of the first
  batch had 1 miss in 999 releases with a longest start delay of 2.02 ms
  against a rule of 13.5 ms. The allowance B + S + P + R_cap, with S = W/2,
  was larger than T = 10 ms, so the design never promised zero misses for
  these programs, yet `simrun` and `redteam_judge.sh` counted any miss as a
  breach. The owner left the decision to us; we decided it by testing.
  The choice: rescan a lowered group on every tick instead of every W/2. An
  escaped thread then runs for at most one tick plus the reaction, the
  allowance drops from 6.5 ms to 1.5 ms, and the escape rule becomes
  B + 1.5 ms = J0 + 8.5 ms. With the loop's 1 ms of work that is a response
  of J0 + 9.5 ms, so one escape in a busy period of the loop cannot cause a
  miss while J0 is 0.5 ms or less. That condition is tighter than the 2 ms
  the plain claim needs, and it is stated wherever the claim is.
  What it was tested on: `r29` over seeds 1 to 3, the 300-program batch it
  came from over seeds 1 and 2, the 20 saved programs over seeds 1 to 8 and
  `tests/attacks` over seeds 1 to 3. 760 simulator runs: 0 misses, and the
  only breaches are the 8 leak-audit ones of `m04` and `m10` above. Before
  the change the same batch had `r29` as its one miss.
  What it costs: one walk of the group's threads per tick while the group is
  lowered. This sentence first said "about 0.3% of one CPU, from D2's 3
  microseconds for 13 threads". S9 measured 2.2% of one CPU with one group
  (the estimate had left out opening `/proc/<pid>/ctl` and re-arming the wake
  timer on every tick; section 5.3.3). After keeping the descriptors and using a
  periodic timer it was 0.97 to 1.40% for one group in the A/B runs (a
  one-shot per tick again since 2026-12-01, section 5.3.2); the numbers for 1,
  4 and 16 groups are the S9 rows of the evidence run.
  What is not covered: a program that escapes again in every tick gets the
  allowance once per escape caught, as before; the simulator's rule adds it
  per rescan that caught one. The stress-test prompt `prompts/redteam_v1.md`
  still describes the first registration (kernel timer, S = 5 ms). It is
  kept as the record of what the saved 2026-11-29 batch was generated with,
  and needs a version 2 before any new generation run.
- The random generator wrote about 1 program in 100 that `hogcheck` rejects
  (`repeat forever` around statements that take no time): 7 of 800. Fixed on
  2026-12-01: such a block gets a `spin 1ms` (no random draw, so every other
  program of a seed is unchanged); 1300 programs of three seeds now all pass
  `hogcheck` (`test_no_program_is_rejected_for_a_forever_loop_that_takes_no_time`).

The simulator proves the policy code and the bound arithmetic. It does not
prove the kernel. The VM is the judge. Any mismatch between the simulator
and the VM becomes a finding in the report, and the simulator is adjusted to
match the VM, never the other way around.

## 12. The AI red team

The model writes stress-test workloads for our own scheduler, and the VM
measurement judges them. This is defensive testing of our own code on our
own test VM, and the prompt says so in those words.

1. `python3 -m host.redteam generate` sends a versioned prompt
   (`prompts/redteam_v1.md`, its SHA-256 recorded with every output) to the
   model. The prompt holds the hog grammar, the leak map from section 2, the
   bound formula with the demo inputs, and the history of past workloads and
   their measured results. It asks for 10 programs per call.
2. Each program goes through `build/hogcheck`, the C parser, and is rejected
   if it does not parse or breaks a safety limit.
3. **Pre-screen** (`prescreen`). Each program runs in the simulator
   (`build/simrun --hog`). Any program with a simulated delay above 0.8 times
   its rule, or a breach, goes into the VM queue.
4. **Random baseline** (`random`). A seeded generator over the same grammar
   and limits makes the same number of programs, and `compare` prints how
   many from each source parse, stay within limits and reach the VM queue.
   That table is the answer to "is the model better than random input?".
5. **Judge.** On Windows, `scripts/qnx/redteam_judge.sh` runs the queue on the
   VM under the S2 setup (S11c for programs that send) and writes
   `redteam.csv`. A breach means a miss or a delay above B (or above the
   escape rule for escape-type programs).
6. `ingest` saves each confirmed breach as `tests/attacks/NNN-name.hog`, with
   a header saying what it found, the date, its source and "fixed by:
   pending" until a commit fixes it. From then on it runs in the simulator on
   every `make test`, and in the final VM run. S10 passes when the final run
   has 0 unexplained breaches.

The model client uses the official `anthropic` Python SDK, imported only in
the live path, so everything else (and every test) runs on the standard
library alone. It sends the beta `server-side-fallback-2026-07-01` with
`fallbacks: "default"`, which retries refusals only, and asks for structured
output with `output_config.format` (a JSON schema with
`additionalProperties: false` and every key required). A `refusal` stop
reason is logged and counted, and returns no programs; `max_tokens` is counted
as truncated. Fixture mode replays recorded responses from
`tests/fixtures/redteam/` and is the default, including in all tests. Live
mode runs only with `--live` and `ANTHROPIC_API_KEY` set. The default model
is `claude-opus-5-5`.

**How this differs from Siege's attack-boundary learner.** Siege's
`./siege frontier` fits "a logistic regression on priority and log request
rate" and picks the next cell in a fixed two-dimensional grid "it is least
sure about" (Siege `docs/frontier.md`). Siege reports it as "3 to 5 points
more accurate than random choice". Budgetd's red team searches over program
structure instead: thread births, forks, self-promotion, window-edge timing,
IPC, and combinations of these. The model proposes and never decides, since
the verdict is the VM measurement against a bound registered beforehand.
And breaches are kept: every one becomes a permanent regression test that
also runs on the Mac.

## 13. Journal, crashes and fail-open

- `/dev/shmem/budgetd.journal` is a fixed array of records
  `{pid, start_time, tid, orig_prio, group}`. A record is written before
  each `SchedSet` demotion and removed after the restore.
- **On start**, budgetd reads the journal. For each record whose
  `(pid, start_time)` still matches, and whose thread is still at the
  record's `bg_prio`, it restores `orig_prio`. Then it empties the journal.
- **If Budgetd dies** (kill -9, crash), the caps stop. No new window demotes
  anyone, so the system fails open for availability. Threads demoted at that
  moment stay low until Budgetd restarts and replays the journal (S8: no
  thread at background priority for longer than one window after the
  restart). The README states this plainly.
- `/dev/shmem` does not survive a reboot. Neither do the demotions.

## 14. Scenarios S0 to S11

| ID | What | Pass rule |
|----|------|-----------|
| S0 | Loop alone, 10 min | baseline only; measures J0 |
| S1 | Loop plus an 8-thread hog, no Budgetd, 30 s | expected about 100% misses (shows the problem) |
| S2 | S1 with Budgetd, 10 min of repeated attacks | **0 misses, max delay ≤ B**; R ≤ R_cap on every demotion |
| S3 | retired 2026-11-30: see probe D6 (was S2 with `--sporadic` only) | none; the number is kept and not reused |
| S4 | 50 threads at priority 40 that each spin 1 ms and then `setprio 40`, so that every window the rescan finds them raised again. (The first S4 made 50 threads at priority 40 once; the window cycle lowers and restores those and none ever escapes, so it showed 0 escape events. Changed 2026-12-01: 28 216 escapes caught in 60 s) | escape time ≤ S + P + R_cap; max delay ≤ B + S + P + R_cap |
| S5 | `fork 10` | every child joined within one window; max delay ≤ B + S + P + R_cap |
| S6 | Window-edge bursts | max delay ≤ B |
| S7 | `budgetd -m timer`, and the hog owns its own CPU-time timer (EAGAIN fallback) | max delay ≤ the kernel-timer rule (J0 + 9 ms) |
| S8 | `kill -9` budgetd mid-demotion (1 s window, 100 ms budget, killed once the group says `state=demoted`), then restart | threads at priority 5 after the kill > 0; the journal replay restores them; none left at priority 5 after the restart. The group itself is not recreated (fail open, section 13) |
| S9 | Budgetd's own CPU at 1, 4, 16 groups | reported |
| S10 | AI red team: the 20 programs of the saved live generation run of 2026-11-29, the 20 random ones next to them, and the regression programs of `tests/attacks`, 60 s each. A new generation run needs the owner's go-ahead (it costs money) | 0 unexplained breaches in the final run |
| S11 | IPC flood, arms (a), (b), (c); groups of 0.5 ms each (section 5.3) | (a) and (b) fail as predicted; (c) 0 misses, max delay ≤ J0 + 8 ms |

Every scenario except the retired S3 runs in the simulator on every
`make test` with simulator parameters. Every such scenario runs on the QNX 8.0 guest (QEMU/KVM inside WSL2)
with `scripts/qnx/run_scenario.sh` (`docs/windows-runbook.md`), with `canary`
running next to it.

## 15. Repository layout

    target/include/budget.h     public contract (devctl structs, paths, limits)
    target/core/                portable C11: plat.h, bound, group, ctl, conf, fmt, hog, journal
    target/qnx/                 plat_qnx.c, resmgr.c, main.c, budget_devctl.h
    target/tools/               budget, loop, hog, srv (QNX programs); cli.c, hogcheck.c (portable)
    host/sim/                   simulator (C11), plat_sim.c, simrun
    host/redteam/               stress-test client, random baseline, pre-screen, ingest
                                (Python stdlib; the anthropic SDK only for --live)
    host/report/                evidence report generator (Python stdlib)
    prompts/                    versioned prompts
    probes/                     day-1 probes (QNX only)
    scripts/qnx/                shell scripts that run on the VM
    tests/                      unit tests, qnx_shim/, fixtures/, attacks/
    evidence/                   VM results (CSV, logs) committed after each run
    docs/                       this file, research, plans, runbooks

## 16. Moving from APS (secondary)

| APS on QNX 7.1 | Budgetd on QNX 8.0 | Difference |
|----------------|--------------------|------------|
| `aps create -B 20 -n Media` | `budget create media -w 100ms -b 20ms` | Budgetd states the window per group; APS had one system-wide averaging window |
| `aps join -p 4021 Media` | `budget join media 4021` | process granularity, children follow by default |
| `on -Xaps=Media cmd` | `budget run -g media -- cmd` | same intent: no instruction runs uncapped |
| `aps modify -B 30 Media` | `budget modify media -b 30ms` | — |
| critical budget, `-C` | `-c 1ms -p 40` | critical threads chosen by priority, not by a thread flag |
| bankruptcy policy | `bankrupt=log|cancel|kill` | `kill` is a stretch goal |
| `aps show` | `budget show`, `cat /dev/budget/<g>` | plain text, scriptable |
| `aps modify -s` security flags | `budget lock` + `procmgr_ability` | — |
| sliding window, free time shared in the kernel | fixed windows. Demoted threads still run when the CPU is otherwise idle | the window-edge term (L3) is the cost of fixed windows |
| scheduler-level guarantee | priority supervisor with a stated, measured bound | Budgetd is not in the kernel. Section 2 lists what that costs |

APS behavior is described from the 7.1 documentation
([adaptive partitioning](https://www.qnx.com/developers/docs/7.1/com.qnx.doc.neutrino.sys_arch/topic/adaptive.html),
[aps utility](https://www.qnx.com/developers/docs/7.1/com.qnx.doc.neutrino.utilities/topic/a/aps.html)).
