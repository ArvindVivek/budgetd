# Video script (under 3 minutes)

Domain-neutral on purpose: a control loop and a hungry neighbor. No cars, no
pumps. Screen recordings come from the VM (`windows-runbook.md` step 8).
Numbers in brackets are filled in from `evidence/report.md`. They are never
rehearsed values.

| Time | Screen | Voice |
|------|--------|-------|
| 0:00 to 0:15 | Terminal: the loop tool printing "period 10 ms, late 0.1 ms" | "This is a control loop. It must run every 10 milliseconds. On QNX it usually does." |
| 0:15 to 0:35 | A second terminal starts `hog`. The loop's miss counter climbs | "Now a neighbor arrives: someone else's program, at a higher priority, and hungry. The loop misses [S1 miss %] of its deadlines." |
| 0:35 to 0:55 | Slide: "QNX 7: adaptive partitioning. QNX 8: discontinued." | "QNX 7 had a tool for this: adaptive partitioning, which fenced a program to a share of the CPU. QNX 8.0 dropped it. What is left works per thread and needs the program to opt in. This neighbor will not opt in." |
| 0:55 to 1:20 | `budget create hungry -w 10ms -b 2ms`, then `budget run -g hungry -- ./hog`. The miss counter stays at 0 | "Budgetd is a service. You give a group a budget, 2 milliseconds every 10, and put the program in it. You don't need its source. When the budget runs out, Budgetd lowers every thread of that program until the window ends." |
| 1:20 to 1:40 | `cat /dev/budget/hungry`; the bound printed by `budget bound` | "Before any test, we wrote down the formula for a bound. With the jitter we measured on this machine, the loop is never more than [B] milliseconds late. Over 10 minutes, the worst we measured was [S2 max] milliseconds, with [S2 misses] misses." |
| 1:40 to 2:10 | S11 three arms side by side | "Here is the attack that beats CPU caps. The neighbor does almost no work itself. It floods a shared server, and the server works at the neighbor's priority. Capping the neighbor alone fails. Capping the server fails too, because the next message lifts it straight back up. What works is lowering the threads that are waiting on that server. Then the server inherits the low priority, and the loop holds." |
| 2:10 to 2:35 | Red-team table: attacks generated, breaches, fixed | "An AI writes stress-test programs for our own scheduler, and we compare it with random programs. The VM judges each one against the bound written down in advance. Every failure becomes a permanent test. [N] programs, [k] failures found and fixed, 0 left unexplained." |
| 2:35 to 2:55 | README's "what leaks" table | "And here is what Budgetd does not cover: mutex inheritance, interrupt time, hypervisor stalls. Each one is named; the ones we can measure are measured. Budgetd: CPU budget caps as a service for QNX 8.0, with an honest map of what leaks." |

Word count target: about 380 words of voice, at a calm pace.
