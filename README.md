# Budgetd

CPU budget caps as a service for QNX 8.0. Cap whole processes you didn't
write, with an honest map of what leaks.

```
budget create hungry -w 10ms -b 2ms     # 2 ms of CPU every 10 ms
budget run -g hungry -- ./someone-elses-program
cat /dev/budget/hungry
```

QNX 8.0 discontinued adaptive partitioning. What is left, `SCHED_SPORADIC`,
works one thread at a time and only for code that asks for it. Budgetd works
on whole processes from the outside. It watches each member's CPU-time clock
with a kernel timer. When the group's budget for the window is spent, it
lowers every member thread to a background priority, and it puts them back
when the window ends. New threads, children and self-promotions are caught
by a rescan. There is no kernel module, no relinking, and no source change in
the capped program.

> Status, 2026-11-29: the core, the scheduler simulator, the QNX layer and
> the stress-test tools are written. Every scenario passes in the simulator
> on the Mac. The QNX code has been checked against the documented
> prototypes but not yet compiled with qcc or run on QNX. No VM results yet;
> every number in brackets is still to be measured.

## For judges

| Question | Where |
|----------|-------|
| What does it guarantee? | A wakeup bound B for a protected loop. The formula and every input except the loop's own idle jitter J0 were committed before the first VM run, in commit `8751de4` ([design 5.3](docs/design.md#53-pre-registered-demo-numbers)). For the demo, B = J0 + 7 ms; J0 is measured on the VM in S0 |
| What does it not guarantee? | Twelve named leaks. Each one is named; the ones we can measure are measured ([design 2](docs/design.md#2-what-it-caps-and-what-leaks-the-honest-map)) |
| What QNX technology does it use? | CPU-time clocks and timers across processes, pulses, `SchedSet`, procfs thread status, process events, abilities, resmgr and devctl ([design 8](docs/design.md#8-qnx-80-apis-used-with-documentation-urls)) |
| The attack that beats CPU caps? | IPC flood through priority inheritance, three arms, two of them predicted to fail ([design 6](docs/design.md#6-named-scenario-the-ipc-flood-s11)) |
| Where does AI come in? | A model writes stress-test workloads for our own scheduler, compared against a random baseline. The VM judges them, and every confirmed failure becomes a regression test ([design 12](docs/design.md#12-the-ai-red-team)) |
| Who else did related work? | [research 4](docs/research.md#4-prior-art-in-this-hackathon) |

## Results

All numbers come from a QNX 8.0 guest under VMware Workstation on a Windows
PC, measured against our own pre-registered bound. They are not QNX
performance claims, and we do not compare them with other systems.

| Scenario | Rule | Measured |
|----------|------|----------|
| S0: loop alone | measures J0 | [J0] |
| S1: hog, no Budgetd | — | [misses] |
| S2: hog, with Budgetd, 10 min | 0 misses, max delay ≤ B | [misses], [max] ([share] of B) |
| S11 (a): IPC flood, cap the hog only | predicted to fail | [result] |
| S11 (b): cap the server too | predicted to relapse | [result] |
| S11 (c): plus sender demotion | max delay ≤ B | [result] |
| S10: stress-test workloads | 0 unexplained failures | [N] workloads, [k] failures |

## Try it on a Mac (no QNX needed)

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
[day-1 probes](docs/day1-probes.md).

Budgetd runs as root and drops what it does not need with
`procmgr_ability()` before it serves requests ([design 9](docs/design.md#9-abilities-least-privilege)).
It keeps `PROCMGR_AID_SCHEDULE` and `PROCMGR_AID_PRIORITY` to change other
processes' thread priorities, and `PROCMGR_AID_XPROCESS_QUERY` to read their
clocks and thread status. Creating a timer on another process's CPU-time
clock fails with EPERM without the right ability (the `timer_create` page
says "see procmgr_ability()"); we expect it to be `XPROCESS_QUERY` and will
confirm it on the VM. If you run Budgetd as a non-root user, grant these.

## Limits worth knowing

- `--sporadic` uses `SCHED_SPORADIC`, whose budget is per thread. A group of
  8 threads gets 8 times its budget. Use it only for single-threaded members.
- `budget create` refuses a group set that cannot fit in the CPU, but fitting
  is not the same as meeting the loop's deadline. `budget bound` is that
  check.
- Numbers from a VM include host stalls the guest cannot see. The report
  flags stalled windows and shows results with and without them.

## If Budgetd dies

The caps stop and everything keeps running (fail open). Threads that were
lowered at that moment stay low until Budgetd restarts and replays its
journal from `/dev/shmem`. Budgetd only ever touches processes that someone
put into a group.

## Docs

- [design.md](docs/design.md): architecture, bound, interfaces, APIs
- [research.md](docs/research.md): the gap, prior art, sources
- [build-plan.md](docs/build-plan.md): tasks and acceptance checks
- [day1-probes.md](docs/day1-probes.md), [windows-runbook.md](docs/windows-runbook.md)

## License

Apache-2.0. See [LICENSE](LICENSE).
