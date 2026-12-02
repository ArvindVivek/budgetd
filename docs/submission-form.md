# Submission form

Answers for the Devpost form, ready to paste. The numbers in "Results" are
written by `scripts/host/fill_results.py` from `evidence/`; after the quiet
run (`evidence/final/`) run it again so they come from there.

**Project name:** Budgetd

**Category:** Low-level Software

**Bonus prize:** Best use of QNX-specific Technologies

**Tagline (under 200 characters):**
CPU budget caps as a service for QNX 8.0: cap whole processes you didn't
write, with a bound written down in advance and an honest map of what leaks.

**Inspiration.**
QNX 8.0 discontinued adaptive partitioning, the scheduler that let teams
fence a program to a share of the CPU. What remains, `SCHED_SPORADIC`, works
one thread at a time and only for code that opts in. We measured it from
another process: eight threads that were each given a small budget took 73%
of a CPU, against a target of 20%. Third-party processes don't opt in, and
their thread counts are not ours to choose.

**What it does.**
Budgetd is a resource manager at `/dev/budget`. You create a group with a
budget per window, and add processes, or launch them with `budget run`.
Every tick, Budgetd reads each member's CPU-time clock. When the group's
budget is spent, it lowers every member thread to a background priority until
the window ends, then puts them back. Children follow their parent into the
group, and a lowered group is rescanned on every tick for threads that raised
themselves or were just created. A crash leaves the system running, and a
journal in `/dev/shmem` puts priorities back on restart. `budget bound`
prints the wakeup bound for a loop and the groups that exist.

**How we built it.**
A portable C11 core holds all the policy behind a small platform interface.
The same core runs on a QNX-like discrete-event scheduler simulator on a
laptop, and on QNX 8.0 using `clock_getcpuclockid`, `timer_create` with
pulses, `SchedSet`, procfs `DCMD_PROC_TIDSTATUS`, `procmgr_event_notify`,
`procmgr_ability`, and the resource-manager framework. The bound (a
response-time analysis with each group as a periodic interferer) was
committed as a formula before the first run on QNX (commit `8751de4`): every
input is fixed except the loop's idle jitter J0, which the guest measures
first. For the demo, B = J0 + 7 ms.

The first registered mechanism was a kernel CPU-time timer per member. On
QNX 8.0 that timer fired up to 2.58 ms late (probe D4, 300 trials at each of
four budgets), against the 1.5 ms the registration needed. Before any
scenario ran, we registered the bound again with a different mechanism:
Budgetd reads every member's clock on every tick, which was at most 1.03 ms
late in the same probe. The old mechanism is still there as `budgetd -m
timer`, and its own scenario (S2T) was run against its original rule: 13
misses in 12 000 releases, longest start delay 11.07 ms. We say so because the
claim "a CPU-time timer fires within a tick" was ours, and it was wrong on
this system. A second finding came from the guest: the kernel's ticks fall at
a different place against `CLOCK_MONOTONIC` on different boots, and on some
boots a request "at the next tick" was served one tick late; Budgetd now
serves a poll at the tick pulse nearest to it. The rule for a thread that
escapes the cap was tightened (B + 1.5 ms) after a simulated program broke
the looser one.

**QNX-specific technologies.** CPU-time clocks and timers across processes;
pulses; `SchedSet` with `SCHED_SETPRIO`; procfs thread status; process
creation events; abilities with lockdown (fork fails after it); resmgr with
devctl; priority inheritance in message passing, both as the attack and as
part of the fix.

**Results.**
<!-- results:begin -->
Measured on a QEMU/KVM guest on an otherwise idle PC; every number is in `evidence/final/` (start with `summary.md`).

S0 measured J0 = 4.54 ms. Without Budgetd the hog made the loop miss 2909 of 3000 deadlines. With a 2 ms in 10 ms cap, S2 had 0 misses in 60000 releases and a longest start delay of 1.39 ms; 0 of the late releases came with the guest's own canary late, 0 with Budgetd's own events late, 0 are attributable to the capped group. In the IPC flood, capping the hog alone missed 11908 of 12000 deadlines, capping the server too missed 11908 of 12000, and lowering the senders as well missed 0 of 12000.
<!-- results:end -->
Stress tests: a model wrote 10 workloads for our scheduler and a random
generator wrote 10 more; each was judged on the guest against the rule
registered in advance, and each failure becomes a regression test. Running
them found four defects in Budgetd (a restore that read the whole thread
list once per thread and starved the loop for 55 s with 250 threads; a server
that kept its client's priority after being lowered, and a sender that queued
behind a busy server and lifted it again, found with the kernel's own event
trace and fixed by holding the senders low; procfs requests with a 30 ms tail),
and the same trace showed that what remains of the late releases belongs to the
machine. All 20 programs and the regression programs pass against their rules in
the final run.

**Challenges.**
The IPC flood: a hog that spends no CPU of its own and asks a shared server
to do the work, which then runs at the hog's priority. Other entries met it
too (credited in the docs). Capping the hog fails, and capping the server too
fails because the next message lifts it again; lowering every thread that
could send to it works. Also timing on a virtual machine, where host stalls
are invisible to the guest, so a program that sleeps to every tick runs next
to every result and each late release is classified instead of excused.

**What we learned.**
That two assumptions we wrote down in advance were wrong on the real system:
the accuracy of the kernel's CPU-time timer, and where "the next tick" falls.
Writing the bound down first meant we could see which one failed and say so.
Also that opening `/proc/<pid>/ctl` for every rescan and re-arming a timer
every tick cost more than the work itself: measuring both halved Budgetd's
own CPU use. And that the kernel's event trace settles arguments that
watchers and guesses do not: it showed a sender lifting a server, a host that
withheld the clock interrupt for 9 ms, and a network stack that deadlocks on two
virtual CPUs, each with a name and a file in `evidence/defects/`.

**What's next.**
Mutex-inheritance accounting, per-thread CPU timers if a later 8.x allows them
across processes, and a sliding window.

**Built with:** c, qnx, posix, python

**Links:** repo https://github.com/ArvindVivek/budgetd (the owner makes it
public at submission); the video link is added after upload.
