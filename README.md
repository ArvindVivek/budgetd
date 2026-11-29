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

> Status, 2026-11-28: design frozen, bound pre-registered, day-1 probes
> written. The core, simulator and QNX layer are being built. No VM results
> yet. Every number below that is in brackets is still to be measured.

## For judges

| Question | Where |
|----------|-------|
| What does it guarantee? | A wakeup bound for a protected loop: B = 7.2 ms in the demo, written down before the first run ([design 5.3](docs/design.md#53-pre-registered-demo-numbers)) |
| What does it not guarantee? | Twelve named leaks, each sized and measured or marked out of scope ([design 2](docs/design.md#2-what-it-caps-and-what-leaks-the-honest-map)) |
| What QNX technology does it use? | CPU-time clocks and timers across processes, pulses, `SchedSet`, procfs thread status, process events, abilities, resmgr and devctl ([design 8](docs/design.md#8-qnx-80-apis-used-with-documentation-urls)) |
| The attack that beats CPU caps? | IPC flood through priority inheritance, three arms, two of them predicted to fail ([design 6](docs/design.md#6-named-scenario-the-ipc-flood-s11)) |
| Where does AI come in? | A red team writes hostile programs, the VM judges them, and every breach becomes a regression test ([design 12](docs/design.md#12-the-ai-red-team)) |
| Who else did related work? | [research 4](docs/research.md#4-prior-art-in-this-hackathon) |

## Results

| Scenario | Bound | Measured |
|----------|-------|----------|
| S1: hog, no Budgetd | — | [misses] |
| S2: hog, with Budgetd, 10 min | 0 misses, ≤ 7.2 ms | [misses], [max] |
| S11 (a): IPC flood, cap the hog only | predicted to fail | [result] |
| S11 (b): cap the server too | predicted to relapse | [result] |
| S11 (c): plus sender demotion | ≤ 7.2 ms | [result] |
| S10: red team | 0 unexplained breaches | [N] attacks, [k] breaches |

## Try it on a Mac (no QNX needed)

    make test        # today: the bound calculator; simulator scenarios as they land
    make check-qnx   # QNX sources checked against the documented prototypes

## Run it on QNX 8.0

See [docs/windows-runbook.md](docs/windows-runbook.md). Start with the
[day-1 probes](docs/day1-probes.md).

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
