# Budgetd

CPU budget caps as a service for QNX 8.0. Cap whole processes you didn't
write, with a bound written down in advance and an honest map of what leaks.

```
budget create hungry -w 10ms -b 2ms     # 2 ms of CPU every 10 ms
budget run -g hungry -- ./someone-elses-program
cat /dev/budget/hungry
```

QNX 8.0 discontinued adaptive partitioning. What is left, `SCHED_SPORADIC`,
works one thread at a time: we measured eight threads that were each given a
small budget taking 73% of a CPU, against a target of 20%
([design 4](docs/design.md#4-group-state-machine-and-demotion-policy)).
Budgetd works on whole processes from the outside. Every tick it reads each
member's CPU-time clock. When the group's budget for the window is spent, it
lowers every member thread to a background priority, and it puts them back
when the window ends. New threads, children and self-promotions are caught
by a rescan on every tick while the group is lowered. There is no kernel
module, no relinking, and no source change in the capped program.

Status, 2026-12-01: the core, the scheduler simulator, the QNX layer and the
stress-test tools are written and run. The gate is green (159 C test cases
plain and under ASan/UBSan, 122 Python tests, `make check-qnx` over 20
files). Every scenario of design 14 has run on a QNX 8.0.0 guest, and the
saved attack programs have been judged on it. The numbers below are
development numbers, taken while other work was running on the same PC; the
run on a quiet machine, which replaces them, is one command
(`scripts/host/quiet_run.sh`). Running that script end to end once, as a
rehearsal, is what found most of the defects listed under "What the guest
taught us".

## For judges

| Question | Where |
|----------|-------|
| What does it guarantee? | A wakeup bound B for a protected loop. The formula and every input except the loop's own idle jitter J0 were committed before the first run on QNX, in commit `8751de4` ([design 5.3](docs/design.md#53-pre-registered-demo-numbers)). For the demo, B = J0 + 7 ms; J0 is measured on the guest in S0 |
| Did the registered mechanism survive? | No, and that is in the record. The first registration used a kernel CPU-time timer per member. Probe D4 measured it firing up to 2.58 ms late, and the registration was made again before any scenario ran: the clock is read on every tick instead. The old mechanism still runs as `budgetd -m timer`, against its own rule, so its result is on the record too: 7 misses in 12 000 releases, longest start delay 9.75 ms ([design 5.3.1](docs/design.md#531-what-was-registered-again-on-2026-11-30-and-why)) |
| What does it not guarantee? | Twelve named leaks. Each one is named; the ones we can measure are measured ([design 2](docs/design.md#2-what-it-caps-and-what-leaks-the-honest-map)) |
| What QNX technology does it use? | CPU-time clocks across processes, pulses and timers, `SchedSet`, procfs thread status, process events, abilities, resmgr and devctl ([design 8](docs/design.md#8-qnx-80-apis-used-with-documentation-urls)) |
| The attack that beats CPU caps? | IPC flood through priority inheritance, three arms, two of them predicted to fail, run on the guest ([design 6](docs/design.md#6-named-scenario-the-ipc-flood-s11)) |
| Where does AI come in? | A model writes stress-test workloads for our own scheduler, compared against a random baseline. The guest judges them, and every confirmed failure becomes a regression test ([design 12](docs/design.md#12-the-ai-red-team)) |
| Who else did related work? | [research 4](docs/research.md#4-prior-art-in-this-hackathon) |

## Results

The machine is a QNX 8.0.0 guest, two virtual CPUs, under QEMU 10.2 with KVM
inside WSL2 on a Windows 11 PC. The guest's virtual CPUs are therefore
scheduled twice by the host, and the guest cannot see when the host takes
one away. A program that sleeps to every tick (the canary,
`target/tools/canary.c`) runs next to every scenario so that each result
carries the machine's own lateness for the same seconds. A late release is
reported as one of three kinds: the canary was late too, Budgetd's own events
were late, or neither, in which case it is attributable to the capped group.
No result is excused; the split says what to look at. These are results
against our own pre-registered bound, not QNX performance claims, and we
compare them with no other system.

<!-- results:begin -->
**Development numbers**: measured while other work was running on the same PC, so the guest's own clock was late at times (the canary column of `summary.md` says when). Every number is in `evidence/dev-2026-11-30b/`. The final run on a quiet machine goes to `evidence/final/` and replaces these.

| Scenario | Result |
|----------|--------|
| S0: loop alone (measures J0) | J0 = 2.85 ms over 12000 releases; the guest's canary was up to 2.81 ms late in the same run |
| S1: 8-thread hog, no Budgetd | 2909 of 3000 releases missed their deadline (expected) |
| S2: same hog under Budgetd, 2 ms in 10 ms | 0 misses in 12000 releases, longest start delay 4.09 ms, p99 1.09 ms (PASS). Late releases: 0 with the canary late too, 0 with budgetd's own events late, 0 attributable to the capped group |
| S2T: the same with `budgetd -m timer` (the first registered mechanism) | 14 misses in 12000 releases, longest start delay 9.22 ms, p99 1.07 ms (FAIL). Late releases: 0 with the canary late too, 1 with budgetd's own events late, 13 attributable to the capped group |
| S4: 50 threads that raise themselves back to priority 40 | 0 misses in 6000 releases, longest start delay 8.21 ms (PASS), 14622 escapes caught |
| S5: 10 forked children | 0 misses in 6000 releases, longest start delay 2.16 ms (PASS) |
| S6: bursts across window edges | 0 misses in 6000 releases, longest start delay 2.14 ms (PASS) |
| S7: `-m timer`, the hog holds its own CPU-time timer | 0 misses in 5000 releases, longest start delay 5.20 ms (PASS) |
| S8: SIGKILL budgetd while a group is lowered, restart | S8: hog threads at priority 5 after the kill 3, journal replay restored 3, at priority 5 after the restart 0: PASS |
| S9: budgetd's own CPU use, 1, 4 and 16 groups | 0.73%, 1.35%, 2.91% of one CPU, with 0, 590 and 418 misses in the loop beside it |
| S11 (a): IPC flood, cap the hog only | 11908 of 12000 releases missed, longest start delay 59997.89 ms (FAIL) |
| S11 (b): cap the server too | 11908 of 12000 releases missed, longest start delay 58440.58 ms (FAIL) |
| S11 (c): plus lowering the senders | 0 of 12000 releases missed, longest start delay 1.61 ms (PASS) |
| S10: regression programs in `tests/attacks` | 2 programs judged, 0 against the rule |
| S10: the 10 programs the AI model wrote (saved batch of 2026-11-29) | 10 programs judged, 0 against the rule |
| S10: the 10 random programs next to them (the baseline) | 10 programs judged, 1 against the rule (r03-random-03) |
<!-- results:end -->

What each number does and does not mean is in
[design 5.4](docs/design.md#54-virtual-machine-caveat) and
[docs/windows-runbook.md](docs/windows-runbook.md) section 4.

## What it costs

Budgetd reads every member's clock on every tick, and a lowered group is
rescanned on every tick. The first S9 measured 2.2% of one CPU with one group
(the design had estimated 0.3%); 3.9% with 4 groups and 9.6% with 16
(`evidence/dev-2026-11-30b/s9_before_cost/`). Probe D7 split the cost of a
tick: re-arming a 1 ms timer every tick cost 12.1 us of CPU against 4.4 us
for a periodic timer armed once, and opening `/proc/<pid>/ctl` for every
rescan cost 8.3 us against 3.1 us on a kept descriptor. Budgetd now uses a
periodic wake timer and keeps the descriptors: 0.97 to 1.40% for one group in
four runs each, interleaved on one boot (`evidence/dev-2026-11-30b/cost_ab.txt`;
the old build gave 2.54 to 3.51%), and in the S9 row above 0.73%, 1.35% and
2.91% for 1, 4 and 16 groups.

## What the guest taught us

Each of these changed the code, and each has its evidence in
[design 5.3.1 to 5.3.4](docs/design.md#531-what-was-registered-again-on-2026-11-30-and-why)
and `evidence/day1/`:

- The kernel's CPU-time timer on another process fires up to 2.58 ms late
  (probe D4), so the clock is read on every tick instead. The first
  mechanism is still there as `budgetd -m timer` and its result is reported.
- Where the kernel's ticks fall against `CLOCK_MONOTONIC` differs from boot
  to boot (probe D8). Asking for a wake-up "at the next tick" was sometimes
  served a tick late and Budgetd polled every other tick; the canary that is
  supposed to measure the guest's noise saw every wake as one tick late.
- Restoring N threads read the whole thread list N times. With 250 threads
  that was 55 ms of Budgetd's time at every window edge, and the loop missed
  5813 of 6000 deadlines. Now 0 of 6000.
- A server lowered while it serves a message at its client's priority keeps
  that priority until it replies: the kernel said priority 5, current priority
  30, and kept saying so after every client was lowered. Budgetd now lowers
  the senders first.
- A request to the process manager's procfs takes 4 to 30 ms in about 4% of
  cases on this guest, and a SchedSet or a clock read never did (probe D11).
  Restore no longer reads procfs.

## Limits worth knowing

- One of the ten random programs (`random-03`, forked children sending
  16 to 28 ms messages to a shared server) still made 31% of the loop's
  releases late on the shared PC, with delays up to 24 ms, and a smaller
  program built from the same idea (`send srv 100 24ms` from two threads) does
  so in 0.3 to 12% of releases. What was fixed on the way and what was ruled
  out is in design 5.3.4; the cause of the rest was not found, and the
  quiet-machine run will show whether it is the shared PC.

## Try it without QNX

    make test        # C suites (plain and ASan), simulator scenarios S0-S11,
                     # host tools, Python suites, shell syntax
    make check-qnx   # QNX sources checked against the documented prototypes
    build/simrun --scenario tests/sim/S2.scn

The stress-test client runs from recorded responses by default:

    python3 -m host.redteam --help

Only `--live` with `ANTHROPIC_API_KEY` set makes a real call, and only that
path needs `pip install -r requirements.txt`.

## Run it on QNX 8.0

See [docs/windows-runbook.md](docs/windows-runbook.md). Start with the
[day-1 probes](docs/day1-probes.md). With the guest up, the whole evidence
run is `scripts/host/quiet_run.sh`.

Budgetd runs as root and drops what it does not need with
`procmgr_ability()` before it serves requests
([design 9](docs/design.md#9-abilities-least-privilege)). It keeps
`PROCMGR_AID_SCHEDULE` and `PROCMGR_AID_PRIORITY` to change other processes'
thread priorities, and `PROCMGR_AID_XPROCESS_QUERY` to read their clocks and
thread status; creating a timer on another process's CPU-time clock works
with only the abilities listed there, and `fork()` fails after the lockdown.
If you run Budgetd as a non-root user, grant these.

- A group's members are lowered, not stopped. A lowered thread still runs
  when nothing above it wants the CPU, so Budgetd protects what runs above
  the background priority, not the machine's idle time.
- `budget create` refuses a group set that cannot fit in the CPU, but fitting
  is not the same as meeting the loop's deadline. `budget bound` is that
  check: with 16 groups the bound is above the loop's period, and the loop
  misses (S9).
- The bound promises no missed deadline only while the loop's own idle
  jitter J0 is small enough (2 ms for the plain claim, 0.5 ms for the escape
  claim). On the shared PC J0 was several milliseconds, so the results say
  whether the mechanism works, and the quiet run says whether the bound holds.
- Numbers from a VM include host stalls the guest cannot see; the canary
  columns show them next to each result.

## If Budgetd dies

The caps stop and everything keeps running (fail open). Threads that were
lowered at that moment stay low until Budgetd restarts and replays its
journal from `/dev/shmem` (S8 shows this on the guest). The restarted
Budgetd does not recreate the groups, so the program runs uncapped until
someone creates the group again. Budgetd only ever touches processes that
someone put into a group.

## Docs

- [design.md](docs/design.md): architecture, bound, interfaces, APIs
- [research.md](docs/research.md): the gap, prior art, sources
- [build-plan.md](docs/build-plan.md): tasks and acceptance checks
- [day1-probes.md](docs/day1-probes.md), [windows-runbook.md](docs/windows-runbook.md)
- [handoff-open-items.md](docs/handoff-open-items.md): state of the QNX phase

## License

Apache-2.0. See [LICENSE](LICENSE).
