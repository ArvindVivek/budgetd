# Submission: Budgetd (YouTube and Devpost)

Copy each field into the Devpost form as is. Every number here comes from `evidence/final/` (the quiet run of
2026-12-01, start with `evidence/final/summary.md`) or from the files named next to it.

Everything to upload is in this folder, `/Users/arvind/Documents/Hackathons/QNX Global Hackathon 2026/budgetd/submission`.

| File | Where it goes |
|---|---|
| `budgetd-demo.mp4` | YouTube video (my voice, no burned captions, 2:54.0). Not in git, only on the MacBook Pro |
| `budgetd-demo.srt` | YouTube captions |
| `youtube-thumbnail.png` | YouTube thumbnail (1280x720) |
| `devpost-thumbnail.png` | Devpost thumbnail (1500x1000) |
| `gallery-01.png` to `gallery-05.png` | Devpost image gallery, in that order |

## Before you submit

- [ ] The video is on YouTube as **Public**, with its captions and thumbnail (Part 1).
- [ ] Its URL is pasted under "Demo video URL" in Part 2 and into the Devpost form.
- [ ] The Devpost thumbnail and the 5 gallery images are uploaded.

# Part 1: YouTube

**Title** (100 characters max)

```
Budgetd: CPU budget caps for whole processes on QNX 8.0 (QNX Global Hackathon)
```

**Description**

```
Budgetd is a small service for QNX 8.0 that caps how much CPU a whole program may use, including programs you didn't write and can't change. You give a group a budget such as 2 ms of CPU every 10 ms, and on every clock tick Budgetd reads each member's CPU-time clock, so once the budget is spent it lowers all of the program's threads to a background priority until the next window starts.

The video attacks a 10 ms control loop three ways, using one continuous screen recording of three shells on the QNX guest: a neighbor's eight busy threads (572 of 1,000 deadlines missed without Budgetd, none with it), killing the guard itself (the threads stay at priority 5 until Budgetd is started again and restores them from its journal), and a flood sent through a shared server (395 of 500 missed, then none once the waiting senders are lowered too).

Everything in this video runs on QNX 8.0 in a QEMU/KVM virtual machine inside WSL2 on a Windows 11 PC, not on device hardware. In the full evidence runs a 10 ms control loop next to an 8-thread CPU hog missed 2,909 of 3,000 deadlines without Budgetd and 0 of 60,000 with it, and every number is in the repo's evidence folder.

Chapters:
0:00 The control task
0:12 Attack one: a neighbor
0:33 The cap
0:52 The window, slowed down
1:10 What QNX provides
1:29 Attack two: the guard is killed
1:45 Attack three: a flood
2:02 The senders, lowered
2:17 The full runs
2:35 Three attacks

Source, build steps and evidence: https://github.com/ArvindVivek/budgetd

Built for the QNX Global Hackathon.
```

**Tags**

```
QNX, QNX 8.0, QNX SDP 8.0, real-time, RTOS, CPU scheduling, embedded systems, resource manager, QEMU, KVM, C, hackathon
```

**Settings**

- Thumbnail: `youtube-thumbnail.png`
- Made for kids: No
- Category: Science & Technology
- Captions: Subtitles > Add language > English > Upload file > "With timing" > `budgetd-demo.srt`
- Visibility: Public (Devpost rejects unlisted and private videos)

To rebuild the same film, run `npm --prefix video ci` and then `npm --prefix video run render`, and copy
`video/out/budgetd-demo-draft-nosubs.mp4` and `video/out/budgetd-demo-draft.srt` here under the names above.

# Part 2: Devpost

## 1. Project overview

**Project name** (60 characters max)

Budgetd: CPU budget caps for whole processes on QNX 8.0

**Elevator pitch** (200 characters max)

A QNX 8.0 resource manager that caps how much CPU a whole program may use, even one you didn't write: it reads the program's CPU clock every tick and lowers its threads once the budget is spent.

**Thumbnail**

`devpost-thumbnail.png` (1500x1000)

## 2. Project details

**About the project**

```markdown
## Inspiration
QNX 7 let you fence a program into a fixed share of the CPU with adaptive partitioning, and QNX 8.0 discontinued it. What is left, `SCHED_SPORADIC` (a per-thread scheduling policy that gives one thread a budget of CPU time per period), only works one thread at a time and only for code that opts in. I measured it on a QNX 8.0 guest from another process, and eight threads that each had a small budget still took 73% of a CPU against a target of 20% (probe D6). The case I kept thinking about is a control loop that has to run every 10 ms on the same box as a vendor's binary that spins on every core it can get, because that vendor isn't going to opt in and its thread count isn't mine to choose.

## What it does
On the quiet run, the 10 ms loop next to an uncapped 8-thread hog missed 2,909 of 3,000 deadlines. Under a 2 ms in 10 ms cap it missed 0 of 60,000, with a longest start delay of 1.39 ms. In the IPC flood, capping the hog alone missed 11,908 of 12,000, capping the server too also missed 11,908, and lowering the senders as well missed 0 of 12,000.

Budgetd is a resource manager (a QNX server that owns a path in the file system and answers `open`, `read` and `devctl` on it) at `/dev/budget`. You create a group with a budget per window, such as `budget create hungry -w 10ms -b 2ms` for 2 ms of CPU every 10 ms, and then add running processes or start one with `budget run -g hungry -- ./someone-elses-program`. On every clock tick Budgetd reads each member's CPU-time clock, and once the group has spent its budget for the window it lowers every member thread to a background priority (5) until the window ends, then puts them back where they were. Children follow their parent into the group, and while a group is lowered it is rescanned on every tick, so threads that raise themselves back up or were just created get caught too.

It also handles the attack that beats a plain CPU cap, which I call the IPC flood: a program that does almost nothing itself and sends messages to a shared server, which then runs at the sender's priority because of QNX's priority inheritance in message passing. If Budgetd dies, everything keeps running (fail open), and a journal in `/dev/shmem` puts every lowered thread back on restart. `budget bound` prints the wakeup bound for a loop given the groups that exist, and `cat /dev/budget/hungry` shows what Budgetd is doing to a group.

## How I built it
All the policy lives in a portable C11 core (`target/core/`) behind a small platform interface, so the same code runs in two places: on a discrete-event simulator of a QNX node that I wrote for the laptop (`host/sim/`), and on QNX 8.0 through `target/qnx/plat_qnx.c`, which uses `clock_getcpuclockid` to read another process's CPU time, `SchedSet` with `SCHED_SETPRIO` to change another process's thread priorities, procfs `DCMD_PROC_TIDSTATUS` to walk its threads, `procmgr_event_notify` for process create and death events, `procmgr_ability` to drop privileges, and the resource-manager framework for `/dev/budget`. The cross-build is `qcc -Vgcc_ntox86_64` with `-Werror` from SDP 8.0, and the target is a QNX 8.0.0 guest under QEMU/KVM inside WSL2 on a Windows 11 PC, since I don't have QNX hardware.

Before the first run on QNX I committed the bound as a formula (a response-time analysis that treats each group as a periodic interferer) in commit `8751de4`, with every input fixed except the loop's own idle jitter J0, which the guest measures first; with the 4.54 ms J0 of the quiet run, the rule for the capped loop works out to 15.04 ms. The first registered mechanism was a kernel CPU-time timer per member, and probe D4 showed it firing up to 2.58 ms late against the 1.5 ms the registration needed, so before any scenario ran I registered again with a different mechanism that reads every clock on every tick (at most 1.03 ms late in the same probe). The old mechanism is still there as `budgetd -m timer`, and its own scenario (S2T) failed its rule with 13 misses in 12,000 releases, which is in the results table because that claim was mine and it was wrong on this system.

For stress testing, a model writes workloads in a small hog language for my own scheduler and a seeded random generator writes the same number next to it. Each program is parsed by a C checker, pre-screened in the simulator and judged on the guest against the rule registered in advance, and every confirmed failure becomes a regression program in `tests/attacks/`.

## Challenges I ran into
The hardest part was the IPC flood, because the obvious fixes both fail and I could only see why with the kernel's own event trace. Capping the hog does nothing since it spends almost no CPU, and capping the server fails too because the next message lifts it straight back to the sender's priority. A sender that queues behind a busy server lifts the server for the rest of that message and nothing from outside lowers it (probe D13), so Budgetd now keeps the senders of a capped server low while the server has a message in hand. In the two programs that used to break the loop, 0 of 112,528 releases were delayed by a lifted server after that change.

The other big one was timing on a virtual machine inside a virtual machine, where the host can take a virtual CPU away and the guest never sees it. So a small program called the canary sleeps to every tick next to every scenario, and each late release is reported as one of three kinds (the canary was late too, Budgetd's own events were late, or neither, which is blamed on the capped group) instead of being excused. The guest also turned up bugs in Budgetd itself, including a restore that read the whole thread list once per thread and made the loop miss 5,813 of 6,000 deadlines with 250 threads (now 0 of 6,000).

## Accomplishments that I'm proud of
What I'm proudest of is that the bound was written down before the first QNX run, so when the guest proved one of my assumptions wrong the record shows it and the failed mechanism is still runnable with its failing number next to it. The README lists fourteen named leaks, the things Budgetd does not cap, and measures the ones it can.

The cost work pleased me too. The first S9 run measured 2.2% of one CPU for one group, and probe D7 showed that re-arming a 1 ms timer every tick and reopening `/proc/<pid>/ctl` for every rescan cost more than the work itself, so I switched to a periodic wake timer and kept the descriptors open. In the quiet run Budgetd used 1.40%, 2.07% and 4.75% of one CPU for 1, 4 and 16 groups.

## What I learned
Two things I believed about QNX 8.0 turned out to be false on this system: how promptly a CPU-time timer on another process fires, and where "the next tick" falls, since the kernel's ticks sit at a different place against `CLOCK_MONOTONIC` on different boots and a wake asked for "at the next tick" was sometimes served a tick late. Writing the bound down first is what let me see which assumption failed and say so plainly.

I also learned to trust the kernel's event trace over guesses. It showed a sender lifting a server, a host that held back the clock interrupt for 9 ms, and `io-sock` (QNX's network stack) deadlocking on two virtual CPUs with its default `net.inet.tcp.per_cpu_timers=1`, and each of those has a name and a file in `evidence/defects/`.

## What's next for Budgetd
The first leak I want to close is mutex priority inheritance (leak L9 in the design), where a lowered thread holding a lock that a higher-priority thread wants is lifted for as long as it holds the lock. Right now that is documented and out of scope, but a vendor library sharing a mutex with the control loop is exactly the kind of program Budgetd is meant for, so I'd like to account that time to the group that held the lock and put it into the bound.

Once that is done, I want to try a sliding window in place of the fixed one, because the window-edge term in the bound (L3) is the price of fixed windows, and per-thread CPU timers across processes if a later 8.x release delivers them on time, which would let Budgetd wait for the budget to run out instead of reading every clock on every tick. I also want to run the whole evidence set on real QNX hardware, because every number here comes from a QEMU/KVM guest nested under Hyper-V, and the canary columns show how much of the remaining lateness belongs to that machine.
```

**Built with** (25 tags max)

c, c11, qnx, qnx-sdp-8.0, qnx-os-8.0, qcc, posix, resource-manager, procfs, qemu, kvm, wsl2, python, claude-api, remotion, typescript, asciinema

**"Try it out" links**

- Source: https://github.com/ArvindVivek/budgetd

**Image gallery** (in this order)

1. `gallery-01.png`: Attack one, live on the QNX 8.0 guest: next to eight busy threads, the 10 ms control loop misses 572 of 1,000 deadlines.
2. `gallery-02.png`: Budgetd started and the same threads run again inside a group capped at 2 ms in every 10 ms: the loop's 1,000 jobs miss none, where next to the uncapped threads it missed 572.
3. `gallery-03.png`: The window stretched to 1 s, so the cap can be watched: the threads run at priority 30 until the allowance is spent, then drop to 5.
4. `gallery-04.png`: Attack three, a flood sent through a shared server: with the waiting senders lowered too, the loop misses none of 500 deadlines, where before it missed 395.
5. `gallery-05.png`: The closing table of the three attacks, from the one recorded take: 572 missed without Budgetd and 0 with it for the neighbor, threads stuck at priority 5 and then restored (the group must be created again) for the killed guard, and 395 missed and 0 missed for the server flood.

**Demo video**

[paste the YouTube URL after upload; it must be Public]

## 3. Additional info (seen by judges only)

**Submitter Type**

Individual

**Submitter Country of Residence**

United States

**Organization name**

(leave blank)

**Is your project new, or did it exist before November 2, 2026?**

New. The first commit is `12f8298` on 2026-11-28 ("Add public contract, platform interface and bound calculator with tests").

**If it existed before November 2, 2026, explain what you built during the hackathon**

N/A

**Category**

Low-level Software

(The old form also named the bonus prize "Best use of QNX-specific Technologies"; pick it too if the form asks.)

**Public repo URL**

https://github.com/ArvindVivek/budgetd

**Build and run instructions (QNX version, target, toolchain)**

```
QNX version: QNX SDP 8.0 (QNX OS 8.0.0), free non-commercial license.
Target: a QNX 8.0 x86_64 guest under QEMU 10.2 with KVM (mkqnximage --type=qemu, 2 vCPUs, 1 GB),
        inside WSL2 Ubuntu on Windows 11. No hardware.
Toolchain: qcc -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror -O2, from the Linux-host SDP 8.0 in WSL2.

On the host:
  make test                      # host gate: C suites plain and under ASan/UBSan, simulator scenarios, Python suites
  make check-qnx                 # QNX sources parsed against the QNX 8.0 prototypes
  . ~/qnx800/qnxsdp-env.sh
  make qnx                       # budgetd, budget, the tools and the probes, into build/qnx/
  scripts/host/guest.sh deploy   # copy build/qnx/ and scripts/qnx/ to /tmp/budgetd on the guest

On the target (scripts/host/guest.sh ssh opens a shell on it):
  sh /tmp/budgetd/scripts/run_scenario.sh S0    # the loop alone: measures J0
  sh /tmp/budgetd/scripts/demo.sh hog           # the loop next to an uncapped 8-thread hog
  sh /tmp/budgetd/scripts/demo.sh cap           # the same hog under 2 ms of CPU every 10 ms
  sh /tmp/budgetd/scripts/run_scenario.sh S2    # the full S2 run, into /tmp/evidence/S2/

The whole evidence run (build, fresh guest, every scenario, fetch, summary) is one command on the host:
  scripts/host/quiet_run.sh
```

Full steps: https://github.com/ArvindVivek/budgetd#run-it-on-qnx-80 and `docs/windows-runbook.md`.

**Explain how your project meets the main technology requirement**

Budgetd is a native QNX 8.0 program built with `qcc` from QNX SDP 8.0 and run on a QNX OS 8.0.0 guest. It needs no kernel module and no change to the capped program, because everything it does goes through interfaces QNX already exposes to a privileged process:

- **CPU-time clocks across processes.** `clock_getcpuclockid` gives Budgetd another process's CPU-time clock, and it reads every member's clock on every tick (`q_proc_cpu_ns` in `target/qnx/plat_qnx.c`). The first design used `timer_create` on that clock with a pulse as the event (`q_cpu_timer_create`, same file), which still runs as `budgetd -m timer`; probe D4 measured it up to 2.58 ms late (`evidence/day1/p4_timergrid.txt`).
- **Pulses and the kernel's tick.** Budgetd wakes on a periodic timer pulse lined up with the tick (`plat_qnx_on_wake` and `q_wake_at` in `target/qnx/plat_qnx.c`, `ClockPeriod` and `MsgRegisterEvent` in `target/qnx/main.c`).
- **`SchedSet` with `SCHED_SETPRIO`.** This lowers and restores another process's threads while keeping their scheduling policy (`q_set_prio` in `target/qnx/plat_qnx.c`); the policy for when and which threads is in `demote_one`, `restore_one` and `demote_senders` in `target/core/group.c`.
- **procfs thread status.** `devctl` with `DCMD_PROC_TIDSTATUS` on a kept `/proc/<pid>/ctl` descriptor walks a process's threads for the rescan (`walk_fd` and `q_threads` in `target/qnx/plat_qnx.c`).
- **Process events.** `procmgr_event_notify` with `PROCMGR_EVENT_PROCESS_CREATE` and `PROCMGR_EVENT_PROCESS_DEATH` lets children follow their parent into a group (`target/qnx/main.c`, `plat_qnx_on_procmgr` in `target/qnx/plat_qnx.c`).
- **Abilities.** `procmgr_ability` drops everything except `PROCMGR_AID_SCHEDULE`, `PROCMGR_AID_PRIORITY` and `PROCMGR_AID_XPROCESS_QUERY` and locks the set, so `fork()` fails afterward (`target/qnx/main.c`).
- **Resource manager and devctl.** `/dev/budget` and one node per group are served with `resmgr_attach` and the iofunc layer (`target/qnx/resmgr.c`, commands in `target/qnx/budget_devctl.h`), and the `budget` CLI talks to it (`target/tools/budget.c`, `target/tools/cli.c`).
- **Priority inheritance in message passing.** This is both the attack (the IPC flood, scenarios S11a to S11c) and part of the fix, where Budgetd holds the senders of a capped server low (`holds_senders` and `begin_hold` in `target/core/group.c`).
- **Shared memory.** The restart journal lives in `/dev/shmem` (`journal_open` in `target/qnx/plat_qnx.c`), and S8 kills Budgetd with SIGKILL while a group is lowered and shows the journal restoring all 3 threads (`evidence/final/S8/verdict.txt`).

The evidence is in `evidence/final/summary.md` and `evidence/final/summary.csv`, with design section 8 (`docs/design.md`) listing every API with its documentation URL. The demo video is built around one continuous recording of three shells on the QNX 8.0 guest, shown in the order it was typed. 0:00 to 0:12 introduces the 10 ms control task, 0:12 to 1:10 shows the cap live (a neighbor's eight threads, then the same threads capped, then the window stretched to 1 s so the priority flips can be watched), 1:10 to 1:29 names the three QNX interfaces and the timer finding, 1:29 to 1:45 kills the guard and restarts it from its journal, 1:45 to 2:17 shows the IPC flood and the fix that lowers the waiting senders, and 2:17 to 2:51 gives the full-run numbers (60,000 releases without a miss, 1.39 ms longest start delay, 1.4% of one CPU, twenty attack programs). The times are scene starts in the final video.

**Upstream project URL**

N/A

**Pull request URL**

N/A

**Codelab link**

N/A

**How likely are you to use QNX again?**

Very likely

**How much did this hackathon help you develop new skills?**

A lot

**Which AI tools have you leveraged while working on this project?** (the form's own label)

I used Claude Code for planning, writing the C core and the QNX layer, the tests, the docs and the demo video, and I checked its work the same way I check my own, with the test gate, `qcc -Werror` and runs on the QNX guest. Budgetd also has one AI feature of its own: a stress-test generator (`host/redteam/`) that calls the Claude API (claude-opus-5-5) to write workloads meant to break my scheduler, next to a seeded random generator as the baseline. Nothing the model writes is trusted, because every program is parsed by a C checker, pre-screened in the simulator and judged on the guest against the rule registered in advance; in the final run all 10 model programs and all 10 random ones stayed within the rule. The evidence run replays the saved batch of 2026-11-29 and makes no API call.

**Eligibility**

- [x] I am at least the age of majority in my jurisdiction of residence.
- [x] I live in an eligible jurisdiction.
- [x] I am not an employee or agent of BlackBerry/QNX, Devpost or their affiliates.

## 4. Submit

- [x] I have read and agree to the Official Rules and Devpost Terms.
