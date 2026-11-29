# Submission form draft

Draft answers for the Devpost form. Values in brackets come from
`evidence/report.md` after the Windows phase. Never submit a bracket.

**Project name:** Budgetd

**Category:** Low-level Software

**Bonus prize:** Best use of QNX-specific Technologies

**Tagline (under 200 characters):**
CPU budget caps as a service for QNX 8.0: cap whole processes you didn't
write, with a bound written down in advance and an honest map of what leaks.

**Inspiration.**
QNX 8.0 discontinued adaptive partitioning, the scheduler that let teams
fence a program to a share of the CPU. What remains, `SCHED_SPORADIC`, works
one thread at a time and only for code that opts in. Third-party processes
don't opt in.

**What it does.**
Budgetd is a resource manager at `/dev/budget`. You create a group with a
budget per window, and add processes, or launch them with `budget run`.
Budgetd watches each member's CPU-time clock with a kernel timer. When the
group's budget is spent, it lowers every member thread to a background
priority until the window ends, then puts them back. Children follow their
parent into the group. A crash leaves the system running, and a journal puts
priorities back on restart.

**How we built it.**
A portable C11 core holds all the policy, behind a small platform interface.
The same core runs on a QNX-like discrete-event scheduler simulator on the
Mac, and on QNX 8.0 using `clock_getcpuclockid`, `timer_create` with pulses,
`SchedSet`, procfs `DCMD_PROC_TIDSTATUS`, `procmgr_event_notify`,
`procmgr_ability`, and the resource-manager framework. The bound (a
response-time analysis with each group as a periodic interferer) was
committed as a formula before the first VM run (commit `8751de4`): every
input is fixed except the loop's idle jitter J0, which the VM measures first.
For the demo, B = J0 + 7 ms.

**QNX-specific technologies.** CPU-time clocks and timers across processes;
pulses; `SchedSet` with `SCHED_SETPRIO`; procfs thread status; process
creation events; abilities with lockdown; resmgr with devctl; priority
inheritance in message passing, both as the attack and as part of the fix.

**Results.**
All numbers come from a QNX 8.0 guest under VMware Workstation on a Windows
PC, measured against our own pre-registered bound. They are not QNX
performance claims, and we do not compare them with other systems.
S0 measured J0 = [J0] ms, so B = [B] ms. S2, 10 minutes: [misses] misses,
max delay [x] ms ([share] of B). S11, IPC flood: the cap alone fails, and so
does capping the server, as predicted. Sender demotion holds at [x] ms.
Stress tests: [N] model-written workloads against [N] random ones; [k]
failures found, each now a regression test.

**Challenges.**
The IPC flood: a hog that spends no CPU of its own. Other entries met it too
(credited in the docs). Also timing on a VM, where host stalls are invisible,
so we flag them and report them instead of excusing them.

**What we learned.** [from the run]

**What's next.** Mutex-inheritance accounting, per-thread CPU timers if 8.0
allows them across processes, and a sliding window.

**Built with:** c, qnx, posix, python

**Links:** repo [url once public], video [url].
