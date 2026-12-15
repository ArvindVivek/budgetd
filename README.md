# Budgetd

CPU budget caps as a service for QNX 8.0. Cap whole processes you didn't
write, with a bound written down in advance and an honest map of what leaks.

[Demo video](https://youtu.be/KtWR9PZPxo0) (under 3 minutes) · [Devpost page](https://devpost.com/software/budgetd-cpu-budget-caps-for-whole-processes-on-qnx-8-0)

```
budget create hungry -w 10ms -b 2ms     # 2 ms of CPU every 10 ms
budget run -g hungry -- ./someone-elses-program
cat /dev/budget/hungry
```

QNX 8.0 discontinued adaptive partitioning. What is left, `SCHED_SPORADIC`,
works one thread at a time: I measured eight threads that were each given a
small budget taking 73% of a CPU, against a target of 20%
([design 4](docs/design.md#4-group-state-machine-and-demotion-policy)).
Budgetd works on whole processes from the outside. Every tick it reads each
member's CPU-time clock. When the group's budget for the window is spent, it
lowers every member thread to a background priority, and it puts them back
when the window ends. New threads, children and self-promotions are caught
by a rescan on every tick while the group is lowered. There is no kernel
module, no relinking, and no source change in the capped program.

Status, 2026-12-01: the core, the scheduler simulator, the QNX layer and the
stress-test tools are written and run. The gate is green (165/165 C test cases (12 746 checks) plain and under ASan/UBSan, 126 Python tests, `make check-qnx` over 22 files, `make qnx` with `-Werror`).
Every scenario of design 14 has run on a QNX 8.0.0 guest, and the saved attack
programs have been judged on it. The numbers below are from the run on a quiet
machine (`evidence/final/`, commit `e99e5b3`, produced by
`scripts/host/quiet_run.sh`): one guest, pinned to two host CPUs, no other guest
and nothing else heavy on the PC. It is still a virtual machine inside a virtual
machine (QEMU/KVM nested under Hyper-V in WSL2), so the guest's own clock was late
by up to 4.5 ms in the idle loop (J0 = 4.54 ms), which every rule includes.

## For judges

| Question | Where |
|----------|-------|
| What does it guarantee? | A wakeup bound B for a protected loop. The formula and every input except the loop's own idle jitter J0 were committed before the first run on QNX, in commit `8751de4` ([design 5.3](docs/design.md#53-pre-registered-demo-numbers)). For the demo, B = J0 + 7 ms; J0 is measured on the guest in S0 |
| Did the registered mechanism survive? | No, and that is in the record. The first registration used a kernel CPU-time timer per member. Probe D4 measured it firing up to 2.58 ms late, and the registration was made again before any scenario ran: the clock is read on every tick instead. The old mechanism still runs as `budgetd -m timer`, against its own rule, so its result is on the record too: 13 misses in 12 000 releases, longest start delay 11.07 ms ([design 5.3.1](docs/design.md#531-what-was-registered-again-on-2026-11-30-and-why)) |
| What does it not guarantee? | Fourteen named leaks. Each one is named; the ones I can measure are measured ([design 2](docs/design.md#2-what-it-caps-and-what-leaks-the-honest-map)) |
| What QNX technology does it use? | CPU-time clocks across processes, pulses and timers, `SchedSet`, procfs thread status, process events, abilities, resmgr and devctl ([design 8](docs/design.md#8-qnx-80-apis-used-with-documentation-urls)) |
| The attack that beats CPU caps? | IPC flood through priority inheritance, three arms, two of them predicted to fail, run on the guest ([design 6](docs/design.md#6-named-scenario-the-ipc-flood-s11)) |
| Where does AI come in? | A model writes stress-test workloads for my own scheduler, compared against a random baseline. The guest judges them, and every confirmed failure becomes a regression test ([design 12](docs/design.md#12-the-ai-red-team)) |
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
against my own pre-registered bound, not QNX performance claims, and I
compare them with no other system.

<!-- results:begin -->
Measured on a QEMU/KVM guest on an otherwise idle PC; every number is in `evidence/final/` (start with `summary.md`).

| Scenario | Result |
|----------|--------|
| S0: loop alone (measures J0) | J0 = 4.54 ms over 60000 releases; the guest's canary was up to 4.52 ms late in the same run |
| S1: 8-thread hog, no Budgetd | 2909 of 3000 releases missed their deadline (expected) |
| S2: same hog under Budgetd, 2 ms in 10 ms | 0 misses in 60000 releases, longest start delay 1.39 ms, p99 0.25 ms (PASS). Late releases: 0 with the canary late too, 0 with budgetd's own events late, 0 attributable to the capped group |
| S2T: the same with `budgetd -m timer` (the first registered mechanism) | 13 misses in 12000 releases, longest start delay 11.07 ms, p99 0.34 ms (FAIL). Late releases: 0 with the canary late too, 1 with budgetd's own events late, 12 attributable to the capped group |
| S4: 50 threads that raise themselves back to priority 40 | 0 misses in 6000 releases, longest start delay 4.07 ms (PASS), 28544 escapes caught |
| S5: 10 forked children | 0 misses in 6000 releases, longest start delay 1.41 ms (PASS) |
| S6: bursts across window edges | 0 misses in 6000 releases, longest start delay 2.02 ms (PASS) |
| S7: `-m timer`, the hog holds its own CPU-time timer | 0 misses in 5000 releases, longest start delay 5.17 ms (PASS) |
| S8: SIGKILL budgetd while a group is lowered, restart | S8: hog threads at priority 5 after the kill 3, journal replay restored 3, at priority 5 after the restart 0: PASS |
| S9: budgetd's own CPU use, 1, 4 and 16 groups | 1.40%, 2.07%, 4.75% of one CPU, with 0, 1 and 1 misses in the loop beside it |
| S11 (a): IPC flood, cap the hog only | 11908 of 12000 releases missed, longest start delay 59998.37 ms (FAIL) |
| S11 (b): cap the server too | 11908 of 12000 releases missed, longest start delay 59669.42 ms (FAIL) |
| S11 (c): plus lowering the senders | 0 of 12000 releases missed, longest start delay 3.11 ms (PASS) |
| S10: regression programs in `tests/attacks` | 3 programs judged, 0 against the rule |
| S10: the 10 programs the AI model wrote (saved batch of 2026-11-29) | 10 programs judged, 0 against the rule |
| S10: the 10 random programs next to them (the baseline) | 10 programs judged, 0 against the rule |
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
the old build gave 2.54 to 3.51%), and in the S9 row above (quiet run) 1.40%, 2.07% and
4.75% for 1, 4 and 16 groups.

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
- A sender that queues behind a busy server lifts the server to the sender's
  priority for the rest of the message, and nothing from outside lowers it
  (probe D13, found with the kernel's event trace). Budgetd now keeps the
  senders of a capped server low while the server has a message in hand; 0 of
  112 528 releases of the two programs that used to break the loop were delayed
  by a lifted server.
- The overshoot above the registered 1.5 ms at exhaustion had a second cause
  besides the stalls of the machine: a periodic wake timer that was served at
  every second tick on some boots. A one-shot timer re-armed every tick took
  98.2% of windows over the limit down to 0.06% on the same boot.
- QNX's network stack, `io-sock`, deadlocks on a two-vCPU guest with its default
  `net.inet.tcp.per_cpu_timers=1` under loopback load; the guest's scripts set
  it to 0 (`evidence/defects/io_sock_root_cause.txt`).

## Limits worth knowing

- A sender that queues behind a busy shared server can lift the server to
  its own priority until the message ends (limit L13). The hold keeps the
  senders low, and in 20 traced runs of the two programs that broke the loop
  before (`random-03` and `x1`) no release was delayed by it. The three
  releases that were more than 3 ms late (longest 4.34 ms, rule 11.5 ms) were
  the host's timer delivery and `io-sock` and other services of the guest that
  run above the loop's priority 20; the same happens with no budgetd on the
  guest (`evidence/defects/residual_after_hold.txt`).
- Every process create or death event makes budgetd read the whole process
  list, so a sustained creation rate of hundreds of processes a second takes
  30 to 43% of a CPU and can starve commands to budgetd (limit L14,
  `evidence/defects/process_churn.txt`).
- The overshoot at exhaustion is at most P + R_cap plus the time the machine
  did not run budgetd's CPU (L11); after the wake-timer fix, 36 of 30 003
  windows (0.12%) in a 300 s run went over 1.5 ms and all 36 are inside an
  interval where a canary on the same CPU was late too.
- Everything was measured in a virtual machine (QEMU/KVM nested under Hyper-V
  in WSL2), not on hardware.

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

- **QNX version:** QNX SDP 8.0 (QNX OS 8.0.0), free non-commercial license.
- **Target:** a QNX 8.0 x86_64 guest under QEMU 10.2 with KVM, built with the
  SDP's `mkqnximage --type=qemu` (2 vCPUs, 1 GB), inside WSL2 Ubuntu on a
  Windows 11 PC. No hardware.
- **Toolchain:** `qcc -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror -O2`
  from the Linux-host SDP 8.0, here in WSL2. The host gate needs only `cc`,
  `make` and `python3`.

```sh
make test                      # host gate on Linux or macOS
make check-qnx                 # QNX sources parsed against the QNX 8.0 prototypes
. ~/qnx800/qnxsdp-env.sh       # then, on a machine with QNX SDP 8.0:
make qnx                       # budgetd, budget, the tools and the probes, into build/qnx/
scripts/host/guest.sh deploy   # copy build/qnx/ and scripts/qnx/ to /tmp/budgetd on the guest
```

On the target (`scripts/host/guest.sh ssh` opens a shell on it):

```sh
sh /tmp/budgetd/scripts/run_scenario.sh S0    # the loop alone: measures J0
sh /tmp/budgetd/scripts/demo.sh hog           # the loop next to an uncapped 8-thread hog
sh /tmp/budgetd/scripts/demo.sh cap           # the same hog under 2 ms of CPU every 10 ms
sh /tmp/budgetd/scripts/run_scenario.sh S2    # the full S2 run, into /tmp/evidence/S2/
```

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
  claim). On this PC J0 was 4.54 ms in the quiet run (the canary beside it was
  4.52 ms late: the host), so the no-miss claim does not cover that boot, and the
  results say that the mechanism works (0 misses in 60 000 releases of S2, rule
  15.0 ms) without claiming the bound.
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
