# Budgetd evidence report (this run had stalled windows)

All numbers come from a QNX 8.0 guest under QEMU/KVM inside WSL2 on a Windows 11 PC, measured against our own pre-registered bound; they are not QNX performance claims.

Source: QNX 8.0 VM. Wakeup bound B: 11.5 ms (computed before the run).

## Headline (all windows)

| Scenario | Misses | Max wakeup delay | Rule | Verdict |
|---|---|---|---|---|
| S0 | 0 (0% of 60000 releases) | 4.5 ms, 39% of B = 11.5 ms | 11.5 ms, 100% of B | pass |
| S1 | 2909 (97% of 3000 releases) | 59996.4 ms, 519968% of B = 11.5 ms | 11.5 ms, 100% of B | FAIL |
| S11a | 11908 (99% of 12000 releases) | 59998.4 ms, 519985% of B = 11.5 ms | 8.5 ms, 74% of B | FAIL |
| S11b | 11908 (99% of 12000 releases) | 59669.4 ms, 517134% of B = 11.5 ms | 16.5 ms, 143% of B | FAIL |
| S11c | 0 (0% of 12000 releases) | 3.1 ms, 27% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| S2 | 0 (0% of 60000 releases) | 1.4 ms, 12% of B = 11.5 ms | 15.0 ms, 130% of B | pass |
| S2T | 13 (0% of 12000 releases) | 11.1 ms, 96% of B = 11.5 ms | 11.5 ms, 100% of B | FAIL |
| S4 | 0 (0% of 6000 releases) | 4.1 ms, 35% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| S5 | 0 (0% of 6000 releases) | 1.4 ms, 12% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| S6 | 0 (0% of 6000 releases) | 2.0 ms, 18% of B = 11.5 ms | 15.0 ms, 130% of B | pass |
| S7 | 0 (0% of 5000 releases) | 5.2 ms, 45% of B = 11.5 ms | 18.0 ms, 156% of B | pass |
| S9/1 | 0 (0% of 6000 releases) | 1.2 ms, 10% of B = 11.5 ms | 11.5 ms, 100% of B | pass |
| S9/16 | 1 (0% of 6000 releases) | 12.4 ms, 107% of B = 11.5 ms | 11.5 ms, 100% of B | FAIL |
| S9/4 | 1 (0% of 6000 releases) | 8.4 ms, 73% of B = 11.5 ms | 11.5 ms, 100% of B | FAIL |
| attacks/000-baseline-spin | 0 (0% of 6000 releases) | 1.5 ms, 13% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| attacks/001-late-sender | 0 (0% of 6000 releases) | 1.3 ms, 11% of B = 11.5 ms | 18.0 ms, 156% of B | pass |
| attacks/002-long-message-flood | 0 (0% of 6000 releases) | 2.6 ms, 22% of B = 11.5 ms | 18.0 ms, 156% of B | pass |
| model/m01-saturate-single-thread | 0 (0% of 6000 releases) | 1.2 ms, 10% of B = 11.5 ms | 15.0 ms, 130% of B | pass |
| model/m02-edge-phase-sweep | 0 (0% of 6000 releases) | 4.6 ms, 40% of B = 11.5 ms | 15.0 ms, 130% of B | pass |
| model/m03-tick-straddle-bursts | 0 (0% of 6000 releases) | 7.8 ms, 67% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| model/m04-many-threads-slow-demotion | 0 (0% of 6000 releases) | 1.2 ms, 11% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| model/m05-spawn-high-while-lowered | 0 (0% of 6000 releases) | 4.3 ms, 37% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| model/m06-setprio-escape-loop | 0 (0% of 6000 releases) | 3.6 ms, 31% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| model/m07-fork-after-exhaust | 0 (0% of 6000 releases) | 4.5 ms, 39% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| model/m08-server-offload | 0 (0% of 6000 releases) | 1.4 ms, 12% of B = 11.5 ms | 18.0 ms, 156% of B | pass |
| model/m09-edge-spawn-combo | 0 (0% of 6000 releases) | 2.2 ms, 19% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| model/m10-microburst-churn | 0 (0% of 6000 releases) | 4.7 ms, 41% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| random/r01-random-01 | 0 (0% of 6000 releases) | 1.1 ms, 9% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| random/r02-random-02 | 0 (0% of 6000 releases) | 2.7 ms, 23% of B = 11.5 ms | 18.0 ms, 156% of B | pass |
| random/r03-random-03 | 0 (0% of 6000 releases) | 2.3 ms, 20% of B = 11.5 ms | 18.0 ms, 156% of B | pass |
| random/r04-random-04 | 0 (0% of 6000 releases) | 1.1 ms, 9% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| random/r05-random-05 | 0 (0% of 6000 releases) | 1.3 ms, 11% of B = 11.5 ms | 15.0 ms, 130% of B | pass |
| random/r06-random-06 | 0 (0% of 6000 releases) | 4.6 ms, 40% of B = 11.5 ms | 18.0 ms, 156% of B | pass |
| random/r07-random-07 | 0 (0% of 6000 releases) | 3.7 ms, 32% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| random/r08-random-08 | 0 (0% of 6000 releases) | 2.1 ms, 18% of B = 11.5 ms | 16.5 ms, 143% of B | pass |
| random/r09-random-09 | 0 (0% of 6000 releases) | 3.7 ms, 32% of B = 11.5 ms | 15.0 ms, 130% of B | pass |
| random/r10-random-10 | 0 (0% of 6000 releases) | 1.6 ms, 14% of B = 11.5 ms | 18.0 ms, 156% of B | pass |

## S0

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 60000 | 60000 |
| Misses | 0 (0% of 60000 releases) | 0 (0% of 60000 releases) |
| Max wakeup delay | 4.5 ms, 39% of B = 11.5 ms | 4.5 ms, 39% of B = 11.5 ms |
| Verdict against the rule (11.5 ms) | pass | pass |

No event log for this scenario, so no window is flagged as stalled and both columns are the same.

## S1

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 3000 | 3000 |
| Misses | 2909 (97% of 3000 releases) | 2909 (97% of 3000 releases) |
| Max wakeup delay | 59996.4 ms, 519968% of B = 11.5 ms | 59996.4 ms, 519968% of B = 11.5 ms |
| Verdict against the rule (11.5 ms) | FAIL | FAIL |

No event log for this scenario, so no window is flagged as stalled and both columns are the same.

## S11a

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 92 |
| Misses | 11908 (99% of 12000 releases) | 0 (0% of 92 releases) |
| Max wakeup delay | 59998.4 ms, 519985% of B = 11.5 ms | 4.5 ms, 39% of B = 11.5 ms |
| Verdict against the rule (8.5 ms) | FAIL | pass |

Stalled windows: 11908 of 12630 (9 flagged by a `window ... stalled=1` event, 11899 by a release late by more than B with no `exhausted` event). 11908 releases are left out of the second column.

## S11b

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 11307 |
| Misses | 11908 (99% of 12000 releases) | 11215 (99% of 11307 releases) |
| Max wakeup delay | 59669.4 ms, 517134% of B = 11.5 ms | 59669.4 ms, 517134% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | FAIL | FAIL |

Stalled windows: 709 of 25255 (27 flagged by a `window ... stalled=1` event, 682 by a release late by more than B with no `exhausted` event). 693 releases are left out of the second column.

## S11c

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 11991 |
| Misses | 0 (0% of 12000 releases) | 0 (0% of 11991 releases) |
| Max wakeup delay | 3.1 ms, 27% of B = 11.5 ms | 3.1 ms, 27% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 19 of 24408 (19 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 9 releases are left out of the second column.

## S2

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 60000 | 59950 |
| Misses | 0 (0% of 60000 releases) | 0 (0% of 59950 releases) |
| Max wakeup delay | 1.4 ms, 12% of B = 11.5 ms | 1.4 ms, 12% of B = 11.5 ms |
| Verdict against the rule (15.0 ms) | pass | pass |

Stalled windows: 52 of 60208 (52 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 50 releases are left out of the second column.

## S2T

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 11988 |
| Misses | 13 (0% of 12000 releases) | 13 (0% of 11988 releases) |
| Max wakeup delay | 11.1 ms, 96% of B = 11.5 ms | 11.1 ms, 96% of B = 11.5 ms |
| Verdict against the rule (11.5 ms) | FAIL | FAIL |

Stalled windows: 12 of 12204 (12 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 12 releases are left out of the second column.

## S4

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5995 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5995 releases) |
| Max wakeup delay | 4.1 ms, 35% of B = 11.5 ms | 4.1 ms, 35% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 5 of 6204 (5 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 5 releases are left out of the second column.

## S5

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5997 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5997 releases) |
| Max wakeup delay | 1.4 ms, 12% of B = 11.5 ms | 1.4 ms, 12% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 3 of 6203 (3 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 3 releases are left out of the second column.

## S6

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5995 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5995 releases) |
| Max wakeup delay | 2.0 ms, 18% of B = 11.5 ms | 2.0 ms, 18% of B = 11.5 ms |
| Verdict against the rule (15.0 ms) | pass | pass |

Stalled windows: 5 of 6204 (5 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 5 releases are left out of the second column.

## S7

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 5000 | 4996 |
| Misses | 0 (0% of 5000 releases) | 0 (0% of 4996 releases) |
| Max wakeup delay | 5.2 ms, 45% of B = 11.5 ms | 5.2 ms, 45% of B = 11.5 ms |
| Verdict against the rule (18.0 ms) | pass | pass |

Stalled windows: 4 of 5304 (4 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 4 releases are left out of the second column.

## S9/1

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5970 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5970 releases) |
| Max wakeup delay | 1.2 ms, 10% of B = 11.5 ms | 1.2 ms, 10% of B = 11.5 ms |
| Verdict against the rule (11.5 ms) | pass | pass |

Stalled windows: 3 of 620 (3 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 30 releases are left out of the second column.

## S9/16

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5993 |
| Misses | 1 (0% of 6000 releases) | 0 (0% of 5993 releases) |
| Max wakeup delay | 12.4 ms, 107% of B = 11.5 ms | 5.4 ms, 47% of B = 11.5 ms |
| Verdict against the rule (11.5 ms) | FAIL | pass |

Stalled windows: 8 of 9925 (8 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 7 releases are left out of the second column.

## S9/4

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5982 |
| Misses | 1 (0% of 6000 releases) | 0 (0% of 5982 releases) |
| Max wakeup delay | 8.4 ms, 73% of B = 11.5 ms | 8.4 ms, 73% of B = 11.5 ms |
| Verdict against the rule (11.5 ms) | FAIL | pass |

Stalled windows: 3 of 2480 (3 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 18 releases are left out of the second column.

## attacks/000-baseline-spin

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5994 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5994 releases) |
| Max wakeup delay | 1.5 ms, 13% of B = 11.5 ms | 1.5 ms, 13% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 6 of 6204 (6 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 6 releases are left out of the second column.

## attacks/001-late-sender

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5993 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5993 releases) |
| Max wakeup delay | 1.3 ms, 11% of B = 11.5 ms | 1.3 ms, 11% of B = 11.5 ms |
| Verdict against the rule (18.0 ms) | pass | pass |

Stalled windows: 8 of 12511 (8 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 7 releases are left out of the second column.

## attacks/002-long-message-flood

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5999 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5999 releases) |
| Max wakeup delay | 2.6 ms, 22% of B = 11.5 ms | 2.6 ms, 22% of B = 11.5 ms |
| Verdict against the rule (18.0 ms) | pass | pass |

Stalled windows: 1 of 12510 (1 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## model/m01-saturate-single-thread

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5993 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5993 releases) |
| Max wakeup delay | 1.2 ms, 10% of B = 11.5 ms | 1.2 ms, 10% of B = 11.5 ms |
| Verdict against the rule (15.0 ms) | pass | pass |

Stalled windows: 7 of 6204 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 7 releases are left out of the second column.

## model/m02-edge-phase-sweep

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5994 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5994 releases) |
| Max wakeup delay | 4.6 ms, 40% of B = 11.5 ms | 4.6 ms, 40% of B = 11.5 ms |
| Verdict against the rule (15.0 ms) | pass | pass |

Stalled windows: 6 of 6203 (6 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 6 releases are left out of the second column.

## model/m03-tick-straddle-bursts

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5994 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5994 releases) |
| Max wakeup delay | 7.8 ms, 67% of B = 11.5 ms | 7.8 ms, 67% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 6 of 6204 (6 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 6 releases are left out of the second column.

## model/m04-many-threads-slow-demotion

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5997 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5997 releases) |
| Max wakeup delay | 1.2 ms, 11% of B = 11.5 ms | 1.2 ms, 11% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 3 of 6204 (3 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 3 releases are left out of the second column.

## model/m05-spawn-high-while-lowered

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5987 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5987 releases) |
| Max wakeup delay | 4.3 ms, 37% of B = 11.5 ms | 4.3 ms, 37% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 13 of 6204 (13 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 13 releases are left out of the second column.

## model/m06-setprio-escape-loop

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5996 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5996 releases) |
| Max wakeup delay | 3.6 ms, 31% of B = 11.5 ms | 3.6 ms, 31% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 4 of 6205 (4 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 4 releases are left out of the second column.

## model/m07-fork-after-exhaust

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5997 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5997 releases) |
| Max wakeup delay | 4.5 ms, 39% of B = 11.5 ms | 4.5 ms, 39% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 4 of 6205 (4 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 3 releases are left out of the second column.

## model/m08-server-offload

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5999 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5999 releases) |
| Max wakeup delay | 1.4 ms, 12% of B = 11.5 ms | 1.4 ms, 12% of B = 11.5 ms |
| Verdict against the rule (18.0 ms) | pass | pass |

Stalled windows: 7 of 12512 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## model/m09-edge-spawn-combo

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5999 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5999 releases) |
| Max wakeup delay | 2.2 ms, 19% of B = 11.5 ms | 2.2 ms, 19% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 1 of 6203 (1 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## model/m10-microburst-churn

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5996 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5996 releases) |
| Max wakeup delay | 4.7 ms, 41% of B = 11.5 ms | 4.7 ms, 41% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 4 of 6204 (4 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 4 releases are left out of the second column.

## random/r01-random-01

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5999 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5999 releases) |
| Max wakeup delay | 1.1 ms, 9% of B = 11.5 ms | 1.1 ms, 9% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 2 of 12510 (2 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## random/r02-random-02

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5999 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5999 releases) |
| Max wakeup delay | 2.7 ms, 23% of B = 11.5 ms | 2.7 ms, 23% of B = 11.5 ms |
| Verdict against the rule (18.0 ms) | pass | pass |

Stalled windows: 4 of 12510 (4 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## random/r03-random-03

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5998 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5998 releases) |
| Max wakeup delay | 2.3 ms, 20% of B = 11.5 ms | 1.6 ms, 14% of B = 11.5 ms |
| Verdict against the rule (18.0 ms) | pass | pass |

Stalled windows: 5 of 12510 (5 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 2 releases are left out of the second column.

## random/r04-random-04

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5995 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5995 releases) |
| Max wakeup delay | 1.1 ms, 9% of B = 11.5 ms | 1.1 ms, 9% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 6 of 6204 (6 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 5 releases are left out of the second column.

## random/r05-random-05

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5999 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5999 releases) |
| Max wakeup delay | 1.3 ms, 11% of B = 11.5 ms | 1.3 ms, 11% of B = 11.5 ms |
| Verdict against the rule (15.0 ms) | pass | pass |

Stalled windows: 1 of 6203 (1 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## random/r06-random-06

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5994 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5994 releases) |
| Max wakeup delay | 4.6 ms, 40% of B = 11.5 ms | 1.7 ms, 15% of B = 11.5 ms |
| Verdict against the rule (18.0 ms) | pass | pass |

Stalled windows: 12 of 12510 (12 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 6 releases are left out of the second column.

## random/r07-random-07

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5993 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5993 releases) |
| Max wakeup delay | 3.7 ms, 32% of B = 11.5 ms | 3.7 ms, 32% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 7 of 6204 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 7 releases are left out of the second column.

## random/r08-random-08

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5960 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5960 releases) |
| Max wakeup delay | 2.1 ms, 18% of B = 11.5 ms | 2.1 ms, 18% of B = 11.5 ms |
| Verdict against the rule (16.5 ms) | pass | pass |

Stalled windows: 40 of 6204 (40 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 40 releases are left out of the second column.

## random/r09-random-09

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 6000 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 6000 releases) |
| Max wakeup delay | 3.7 ms, 32% of B = 11.5 ms | 3.7 ms, 32% of B = 11.5 ms |
| Verdict against the rule (15.0 ms) | pass | pass |

Stalled windows: 0 of 6204.

## random/r10-random-10

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5987 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5987 releases) |
| Max wakeup delay | 1.6 ms, 14% of B = 11.5 ms | 1.6 ms, 14% of B = 11.5 ms |
| Verdict against the rule (18.0 ms) | pass | pass |

Stalled windows: 13 of 12510 (13 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 13 releases are left out of the second column.

## How to read this

- The headline is the all-windows column. Nothing is removed from it.
- The second column leaves out stalled windows, to show how much of a result is the hypervisor and not the scheduler. It never replaces the headline.
- A window is stalled when its `window` event says `stalled=1`, or when a release in it was late by more than B in a window with no `exhausted` event.
- The percentage next to a delay is the delay divided by B. A miss is a release that finished more than one period after its planned time.

