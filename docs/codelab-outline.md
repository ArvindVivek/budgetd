# Codelab outline (backup only)

The Codelab bonus is planned for a different entry. This outline exists only
in case that plan changes. Do not spend build time on it unless the owner
says so.

Title: "Cap a process you didn't write: CPU-time timers and SchedSet on QNX 8.0"

Length: about 45 minutes. Needs QNX SDP 8.0 and a QNX 8.0 VM.

1. **Why** (3 min). APS is gone in 8.0. `SCHED_SPORADIC` is per thread and
   opt-in, and setting it from outside does not cap a multi-threaded process
   (probe D6: 8 threads at 250 us per 10 ms each took 73% of a CPU). Goal:
   cap a hog that you cannot change.
2. **Read another process's CPU clock** (5 min). `clock_getcpuclockid`,
   `clock_gettime`. Exercise: print a spinning child's CPU time every 100 ms.
3. **A timer on that clock** (8 min). `timer_create` with `SIGEV_PULSE`,
   a private channel, `MsgReceivePulse`. The registered-event rule. Measure
   the overshoot against the tick (`ClockPeriod`).
4. **Walk and demote threads** (8 min). `/proc/<pid>/ctl`,
   `DCMD_PROC_TIDSTATUS`, `SchedSet(..., SCHED_SETPRIO, ...)`, then restore.
   Time it with `ClockCycles`.
5. **Windows** (6 min). A `CLOCK_MONOTONIC` periodic timer restores the
   threads. Run the 100 Hz loop next to the hog, before and after.
6. **The trap** (8 min). An IPC flood and priority inheritance. Demote the
   server and watch it relapse, then demote the senders.
7. **Lock it down** (4 min). `procmgr_ability`, and what to keep.
8. **Wrap-up** (3 min). What still leaks, and a pointer to Budgetd.

Each step reuses code from `probes/`, so the codelab can be written in a day
if needed.
