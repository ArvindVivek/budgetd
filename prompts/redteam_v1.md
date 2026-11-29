# Stress-test workloads for a CPU budget (prompt version 1)

We wrote a small scheduler add-on called Budgetd for QNX 8.0. It gives a group
of processes a CPU budget per time window. When the group uses up its budget,
Budgetd lowers the priority of its threads until the next window starts. The
point of the budget is a promise: a protected, higher-priority periodic loop
always wakes up within a bound B of its planned time, no matter what the
capped group does.

You are helping us test our own work. We want stress-test workloads for the
budget: programs that make our own scheduler break its promised bound, so that
we can find the cause and fix it. Everything runs only inside our own test
virtual machine. A workload that finds nothing is useful too, because we keep
the history of what was tried.

## The setup

- The protected loop runs at priority 20 on CPU 1. It wakes every 10 ms (100 Hz)
  and works for about 1 ms.
- Your program runs as a member of the capped group "hungry", on the same CPU, at
  priority 30. That is above the loop, so only the budget protects the loop.
- The group "hungry" has a window W of 10 ms and a budget C of 2 ms (20% of a
  CPU). When the budget is used up, its threads drop to priority 5, below the
  loop. At the next window they are restored.
- Budgetd itself runs on CPU 0 at priority 60.
- We measure the wakeup delay of the loop: the time from its planned release to
  the moment it runs. We also count missed deadlines (a release that finishes
  more than one period late).
- A workload "finds a problem" when the loop misses a deadline, or its largest
  wakeup delay is above the rule for that workload. The rule is B, or
  B + S + P + R_cap ({{ESCAPE_RULE_MS}} ms) for a workload that changes priorities
  or starts processes (it uses `setprio`, `spawn ... prio`, or `fork`).

## The workload language

A program is plain text. Put one statement per line, or several on one line
separated by `;`. A block is `{ ... }` on one line, for example
`repeat 5 { spin 1ms; sleep 9ms }`, or a `{` that ends a line with the `}` alone
on a later line. `#` starts a comment. A DUR is a whole number with a unit:
`us`, `ms` or `s` (write `1500us`, never `1.5ms`).

    spin DUR                      use DUR of CPU time on this thread
    sleep DUR                     block for DUR of wall-clock time
    setprio P                     set this thread's own priority to P
    spawn N inherit { ... }       start N threads that each run the block and exit,
                                  at the starting thread's priority; does not wait
    spawn N prio P { ... }        the same, with priority P
    thread { ... }                the same as spawn 1 inherit { ... }
    fork N { ... }                start N child processes whose main thread runs the
                                  block at the caller's priority; does not wait
    edge ON OFF N                 N times: sleep until the next multiple of ON+OFF
                                  since the process started, then spin ON
    send NAME N DUR               N times (or `forever`): send a message to the server
                                  called NAME asking for DUR of its CPU time, and wait
                                  for the reply (the test server is called srv)
    repeat N { ... }              run the block N times (or `repeat forever { ... }`)

When a thread reaches the end of its block it exits. When the main thread
reaches the end of the program, the process waits for every thread and child it
started, then exits. Every program is stopped after 60 s of wall-clock time.

Safety limits, checked before anything runs (a program that breaks one is thrown
away, so stay inside them):

- at most 256 threads in total, and at most 32 forked processes in total; counts
  multiply through enclosing finite `repeat`, `spawn` and `fork` counts
- `spawn`, `thread` and `fork` are not allowed anywhere inside `repeat forever`,
  because they would start an unbounded number of threads
- blocks nest at most 8 deep, at most 1024 statements, at most 65536 characters
- priorities are 1 to 62; every count is at least 1; every DUR is 1us to 60s
- server names use letters, digits, `_` and `-`, up to 15 characters

Examples:

    spin 3ms
    spawn 50 prio 40 { spin 1s }
    spawn 8 inherit { repeat forever { spin 10ms } }
    fork 10 { spin 2s }
    edge 2ms 8ms 100
    send srv 1000 2ms
    repeat 20 { setprio 40; spin 2ms; sleep 8ms }

## Where the scheduler can lose time (the leak map)

Each leak has a size. The bound adds up the ones marked "covered". A good
workload aims at one leak, or at the way two leaks combine.

| Id | What happens | Size per window | Covered by the bound |
|----|--------------|-----------------|----------------------|
| L1 | Timer granularity: a CPU-time timer fires on the next clock tick after the budget is used | up to one tick P (1 ms) | yes |
| L2 | Reaction: delivering the timer pulse and lowering every thread's priority takes time | up to R_cap (0.5 ms); a slower reaction is logged | yes |
| L3 | Window edge: a group can spend C at the end of one window and C again at the start of the next | the "+1" window in the sum below | yes |
| L4 | Critical budget: threads at or above a critical priority may spend Bc more | Bc (0 in this setup) | yes |
| L5 | A thread created with an explicit high priority while the group is lowered | until the next rescan: S + P + R_cap (S = 5 ms) | yes, as a separate allowance |
| L6 | A member raising its own priority while it is lowered | S + P + R_cap | yes, as a separate allowance |
| L7 | Poll mode: the member already owns the one timer allowed on its CPU clock, so Budgetd checks once per tick | one extra tick P | yes |
| L8 | Work a shared server does for a member, at the member's priority | not bounded unless handled | only with `send` and sender demotion |
| L9 | Mutex priority inheritance | the length of the critical section | no, out of scope |
| L10 | Interrupt threads and kernel time that no member's CPU clock records | not attributable | no, out of scope |
| L11 | Pauses of the virtual machine host | not visible to the guest | no, flagged and never excused |
| L12 | Budgetd's own CPU use | counted in J0 | through J0 |

More than one CPU: a member with threads on k CPUs uses its budget up to k times
faster in wall-clock time, and its CPU clock can overshoot by up to k ticks.

## The promised bound

Leak per window for a group: L = C + Bc + P + R_cap, with the demo numbers
C = 2 ms, Bc = 0, P = 1 ms, R_cap = 0.5 ms, so L = 3.5 ms.

Interference on the loop over any interval of length x, with fixed windows of
length W, is at most the sum over groups of (ceil(x / W) + 1) * L.

The wakeup bound B is the least fixed point of

    x = J0 + sum over groups g of (ceil(x / W_g) + 1) * L_g

where J0 is the loop's own release jitter with no load (measured: {{J0_MS}} ms).
With one group, W = 10 ms and L = 3.5 ms, B = {{BOUND_MS}} ms. The escape rule is
B + S + P + R_cap = {{ESCAPE_RULE_MS}} ms (S = 5 ms). Poll mode adds one more tick to L.

A workload only matters if its largest delay gets close to B or goes over it.

## What we already tried

{{HISTORY}}

## Your task

Write exactly {{COUNT}} new, different programs in the language above. Each one
should aim at a different leak or a different mix of leaks. Do not repeat a
program from the history. Prefer shapes that earlier results show came close to
the bound, and also try some that nobody has tried. Every program must stay
inside the safety limits.

For each program give:

- `name`: lowercase letters, digits and dashes, at most 32 characters
- `idea`: one sentence on what the program does and why the scheduler might get it wrong
- `leak`: the leak id it aims at (for example `L3`), or `mix`
- `program`: the program text, with newlines where you want them

Reply with the JSON object that the response format asks for, and nothing else.
