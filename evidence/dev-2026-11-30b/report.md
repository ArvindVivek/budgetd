# Budgetd evidence report (this run had stalled windows)

All numbers come from a QNX 8.0 guest under QEMU/KVM inside WSL2 on a Windows 11 PC, measured against our own pre-registered bound; they are not QNX performance claims.

Source: QNX 8.0 VM. Wakeup bound B: 9.8 ms (computed before the run).

## Headline (all windows)

| Scenario | Misses | Max wakeup delay | Rule | Verdict |
|---|---|---|---|---|
| S0 | 0 (0% of 12000 releases) | 2.8 ms, 29% of B = 9.8 ms | 9.8 ms, 100% of B | pass |
| S1 | 2909 (97% of 3000 releases) | 59996.4 ms, 609286% of B = 9.8 ms | 9.8 ms, 100% of B | FAIL |
| S11a | 11908 (99% of 12000 releases) | 59997.9 ms, 609301% of B = 9.8 ms | 6.8 ms, 70% of B | FAIL |
| S11b | 11908 (99% of 12000 releases) | 58440.6 ms, 593486% of B = 9.8 ms | 14.8 ms, 151% of B | FAIL |
| S11c | 0 (0% of 12000 releases) | 1.6 ms, 16% of B = 9.8 ms | 14.8 ms, 151% of B | pass |
| S2 | 0 (0% of 12000 releases) | 4.1 ms, 42% of B = 9.8 ms | 9.8 ms, 100% of B | pass |
| S2T | 14 (0% of 12000 releases) | 9.2 ms, 94% of B = 9.8 ms | 9.8 ms, 100% of B | FAIL |
| S4 | 0 (0% of 6000 releases) | 8.2 ms, 83% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| S5 | 0 (0% of 6000 releases) | 2.2 ms, 22% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| S6 | 0 (0% of 6000 releases) | 2.1 ms, 22% of B = 9.8 ms | 9.8 ms, 100% of B | pass |
| S7 | 0 (0% of 5000 releases) | 5.2 ms, 53% of B = 9.8 ms | 16.3 ms, 166% of B | pass |
| S9/1 | 0 (0% of 6000 releases) | 2.3 ms, 23% of B = 9.8 ms | 9.8 ms, 100% of B | pass |
| S9/16 | 418 (7% of 6000 releases) | 19.2 ms, 194% of B = 9.8 ms | 9.8 ms, 100% of B | FAIL |
| S9/4 | 590 (10% of 6000 releases) | 16.1 ms, 163% of B = 9.8 ms | 9.8 ms, 100% of B | FAIL |
| attacks/000-baseline-spin | 0 (0% of 6000 releases) | 5.2 ms, 53% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| attacks/001-late-sender | 0 (0% of 6000 releases) | 2.0 ms, 21% of B = 9.8 ms | 16.3 ms, 166% of B | pass |
| model/m01-saturate-single-thread | 0 (0% of 6000 releases) | 5.1 ms, 52% of B = 9.8 ms | 9.8 ms, 100% of B | pass |
| model/m02-edge-phase-sweep | 0 (0% of 6000 releases) | 5.2 ms, 53% of B = 9.8 ms | 9.8 ms, 100% of B | pass |
| model/m03-tick-straddle-bursts | 0 (0% of 6000 releases) | 5.3 ms, 54% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| model/m04-many-threads-slow-demotion | 0 (0% of 6000 releases) | 5.9 ms, 60% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| model/m05-spawn-high-while-lowered | 0 (0% of 6000 releases) | 5.4 ms, 55% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| model/m06-setprio-escape-loop | 0 (0% of 6000 releases) | 5.1 ms, 52% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| model/m07-fork-after-exhaust | 0 (0% of 6000 releases) | 3.1 ms, 32% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| model/m08-server-offload | 0 (0% of 6000 releases) | 6.1 ms, 62% of B = 9.8 ms | 16.3 ms, 166% of B | pass |
| model/m09-edge-spawn-combo | 0 (0% of 6000 releases) | 4.6 ms, 47% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| model/m10-microburst-churn | 0 (0% of 6000 releases) | 1.4 ms, 14% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| random/r01-random-01 | 0 (0% of 6000 releases) | 1.9 ms, 20% of B = 9.8 ms | 14.8 ms, 151% of B | pass |
| random/r02-random-02 | 0 (0% of 6000 releases) | 2.0 ms, 21% of B = 9.8 ms | 16.3 ms, 166% of B | pass |
| random/r03-random-03 | 1887 (31% of 6000 releases) | 24.2 ms, 246% of B = 9.8 ms | 16.3 ms, 166% of B | FAIL |
| random/r04-random-04 | 0 (0% of 6000 releases) | 5.2 ms, 53% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| random/r05-random-05 | 0 (0% of 6000 releases) | 4.1 ms, 42% of B = 9.8 ms | 9.8 ms, 100% of B | pass |
| random/r06-random-06 | 0 (0% of 6000 releases) | 1.4 ms, 14% of B = 9.8 ms | 16.3 ms, 166% of B | pass |
| random/r07-random-07 | 0 (0% of 6000 releases) | 4.1 ms, 42% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| random/r08-random-08 | 0 (0% of 6000 releases) | 2.1 ms, 21% of B = 9.8 ms | 11.3 ms, 115% of B | pass |
| random/r09-random-09 | 0 (0% of 6000 releases) | 3.1 ms, 31% of B = 9.8 ms | 9.8 ms, 100% of B | pass |
| random/r10-random-10 | 0 (0% of 6000 releases) | 3.1 ms, 31% of B = 9.8 ms | 16.3 ms, 166% of B | pass |

## S0

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 12000 |
| Misses | 0 (0% of 12000 releases) | 0 (0% of 12000 releases) |
| Max wakeup delay | 2.8 ms, 29% of B = 9.8 ms | 2.8 ms, 29% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | pass | pass |

No event log for this scenario, so no window is flagged as stalled and both columns are the same.

## S1

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 3000 | 3000 |
| Misses | 2909 (97% of 3000 releases) | 2909 (97% of 3000 releases) |
| Max wakeup delay | 59996.4 ms, 609286% of B = 9.8 ms | 59996.4 ms, 609286% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | FAIL | FAIL |

No event log for this scenario, so no window is flagged as stalled and both columns are the same.

## S11a

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 92 |
| Misses | 11908 (99% of 12000 releases) | 0 (0% of 92 releases) |
| Max wakeup delay | 59997.9 ms, 609301% of B = 9.8 ms | 8.7 ms, 89% of B = 9.8 ms |
| Verdict against the rule (6.8 ms) | FAIL | FAIL |

Stalled windows: 11909 of 12630 (5 flagged by a `window ... stalled=1` event, 11904 by a release late by more than B with no `exhausted` event). 11908 releases are left out of the second column.

## S11b

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 11329 |
| Misses | 11908 (99% of 12000 releases) | 11237 (99% of 11329 releases) |
| Max wakeup delay | 58440.6 ms, 593486% of B = 9.8 ms | 58440.6 ms, 593486% of B = 9.8 ms |
| Verdict against the rule (14.8 ms) | FAIL | FAIL |

Stalled windows: 676 of 25228 (8 flagged by a `window ... stalled=1` event, 668 by a release late by more than B with no `exhausted` event). 671 releases are left out of the second column.

## S11c

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 11999 |
| Misses | 0 (0% of 12000 releases) | 0 (0% of 11999 releases) |
| Max wakeup delay | 1.6 ms, 16% of B = 9.8 ms | 1.6 ms, 16% of B = 9.8 ms |
| Verdict against the rule (14.8 ms) | pass | pass |

Stalled windows: 5 of 24408 (5 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## S2

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 11994 |
| Misses | 0 (0% of 12000 releases) | 0 (0% of 11994 releases) |
| Max wakeup delay | 4.1 ms, 42% of B = 9.8 ms | 4.1 ms, 42% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | pass | pass |

Stalled windows: 7 of 12204 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 6 releases are left out of the second column.

## S2T

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12000 | 11993 |
| Misses | 14 (0% of 12000 releases) | 14 (0% of 11993 releases) |
| Max wakeup delay | 9.2 ms, 94% of B = 9.8 ms | 9.2 ms, 94% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | FAIL | FAIL |

Stalled windows: 7 of 12203 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 7 releases are left out of the second column.

## S4

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5996 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5996 releases) |
| Max wakeup delay | 8.2 ms, 83% of B = 9.8 ms | 8.2 ms, 83% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 5 of 6203 (5 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 4 releases are left out of the second column.

## S5

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 6000 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 6000 releases) |
| Max wakeup delay | 2.2 ms, 22% of B = 9.8 ms | 2.2 ms, 22% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 2 of 6203 (2 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 0 releases are left out of the second column.

## S6

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5999 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5999 releases) |
| Max wakeup delay | 2.1 ms, 22% of B = 9.8 ms | 2.1 ms, 22% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | pass | pass |

Stalled windows: 1 of 6204 (1 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## S7

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 5000 | 4999 |
| Misses | 0 (0% of 5000 releases) | 0 (0% of 4999 releases) |
| Max wakeup delay | 5.2 ms, 53% of B = 9.8 ms | 5.2 ms, 53% of B = 9.8 ms |
| Verdict against the rule (16.3 ms) | pass | pass |

Stalled windows: 1 of 5303 (1 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## S9/1

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 6000 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 6000 releases) |
| Max wakeup delay | 2.3 ms, 23% of B = 9.8 ms | 2.3 ms, 23% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | pass | pass |

Stalled windows: 0 of 620.

## S9/16

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5997 |
| Misses | 418 (7% of 6000 releases) | 418 (7% of 5997 releases) |
| Max wakeup delay | 19.2 ms, 194% of B = 9.8 ms | 19.2 ms, 194% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | FAIL | FAIL |

Stalled windows: 4 of 9927 (4 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 3 releases are left out of the second column.

## S9/4

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 6000 |
| Misses | 590 (10% of 6000 releases) | 590 (10% of 6000 releases) |
| Max wakeup delay | 16.1 ms, 163% of B = 9.8 ms | 16.1 ms, 163% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | FAIL | FAIL |

Stalled windows: 0 of 2480.

## attacks/000-baseline-spin

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5995 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5995 releases) |
| Max wakeup delay | 5.2 ms, 53% of B = 9.8 ms | 5.2 ms, 53% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 7 of 6204 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 5 releases are left out of the second column.

## attacks/001-late-sender

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5997 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5997 releases) |
| Max wakeup delay | 2.0 ms, 21% of B = 9.8 ms | 2.0 ms, 21% of B = 9.8 ms |
| Verdict against the rule (16.3 ms) | pass | pass |

Stalled windows: 6 of 12511 (6 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 3 releases are left out of the second column.

## model/m01-saturate-single-thread

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5997 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5997 releases) |
| Max wakeup delay | 5.1 ms, 52% of B = 9.8 ms | 5.1 ms, 52% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | pass | pass |

Stalled windows: 6 of 6205 (6 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 3 releases are left out of the second column.

## model/m02-edge-phase-sweep

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5995 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5995 releases) |
| Max wakeup delay | 5.2 ms, 53% of B = 9.8 ms | 5.2 ms, 53% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | pass | pass |

Stalled windows: 7 of 6205 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 5 releases are left out of the second column.

## model/m03-tick-straddle-bursts

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5994 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5994 releases) |
| Max wakeup delay | 5.3 ms, 54% of B = 9.8 ms | 5.3 ms, 54% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 7 of 6204 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 6 releases are left out of the second column.

## model/m04-many-threads-slow-demotion

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5999 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5999 releases) |
| Max wakeup delay | 5.9 ms, 60% of B = 9.8 ms | 5.9 ms, 60% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 2 of 6204 (2 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 1 releases are left out of the second column.

## model/m05-spawn-high-while-lowered

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5804 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5804 releases) |
| Max wakeup delay | 5.4 ms, 55% of B = 9.8 ms | 5.4 ms, 55% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 196 of 6203 (196 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 196 releases are left out of the second column.

## model/m06-setprio-escape-loop

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 6000 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 6000 releases) |
| Max wakeup delay | 5.1 ms, 52% of B = 9.8 ms | 5.1 ms, 52% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 0 of 6204.

## model/m07-fork-after-exhaust

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5993 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5993 releases) |
| Max wakeup delay | 3.1 ms, 32% of B = 9.8 ms | 3.1 ms, 32% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 7 of 6204 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 7 releases are left out of the second column.

## model/m08-server-offload

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5995 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5995 releases) |
| Max wakeup delay | 6.1 ms, 62% of B = 9.8 ms | 6.1 ms, 62% of B = 9.8 ms |
| Verdict against the rule (16.3 ms) | pass | pass |

Stalled windows: 8 of 12510 (8 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 5 releases are left out of the second column.

## model/m09-edge-spawn-combo

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5988 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5988 releases) |
| Max wakeup delay | 4.6 ms, 47% of B = 9.8 ms | 4.6 ms, 47% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 14 of 6203 (14 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 12 releases are left out of the second column.

## model/m10-microburst-churn

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5997 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5997 releases) |
| Max wakeup delay | 1.4 ms, 14% of B = 9.8 ms | 1.4 ms, 14% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 5 of 6204 (5 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 3 releases are left out of the second column.

## random/r01-random-01

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5996 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5996 releases) |
| Max wakeup delay | 1.9 ms, 20% of B = 9.8 ms | 1.9 ms, 20% of B = 9.8 ms |
| Verdict against the rule (14.8 ms) | pass | pass |

Stalled windows: 6 of 12511 (6 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 4 releases are left out of the second column.

## random/r02-random-02

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5996 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5996 releases) |
| Max wakeup delay | 2.0 ms, 21% of B = 9.8 ms | 2.0 ms, 21% of B = 9.8 ms |
| Verdict against the rule (16.3 ms) | pass | pass |

Stalled windows: 6 of 12511 (6 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 4 releases are left out of the second column.

## random/r03-random-03

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5996 |
| Misses | 1887 (31% of 6000 releases) | 1886 (31% of 5996 releases) |
| Max wakeup delay | 24.2 ms, 246% of B = 9.8 ms | 24.2 ms, 246% of B = 9.8 ms |
| Verdict against the rule (16.3 ms) | FAIL | FAIL |

Stalled windows: 8 of 12509 (8 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 4 releases are left out of the second column.

## random/r04-random-04

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5998 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5998 releases) |
| Max wakeup delay | 5.2 ms, 53% of B = 9.8 ms | 5.2 ms, 53% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 2 of 6204 (2 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 2 releases are left out of the second column.

## random/r05-random-05

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5815 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5815 releases) |
| Max wakeup delay | 4.1 ms, 42% of B = 9.8 ms | 4.1 ms, 42% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | pass | pass |

Stalled windows: 185 of 6203 (185 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 185 releases are left out of the second column.

## random/r06-random-06

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5993 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5993 releases) |
| Max wakeup delay | 1.4 ms, 14% of B = 9.8 ms | 1.4 ms, 14% of B = 9.8 ms |
| Verdict against the rule (16.3 ms) | pass | pass |

Stalled windows: 13 of 12510 (13 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 7 releases are left out of the second column.

## random/r07-random-07

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5992 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5992 releases) |
| Max wakeup delay | 4.1 ms, 42% of B = 9.8 ms | 4.1 ms, 42% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 9 of 6204 (9 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 8 releases are left out of the second column.

## random/r08-random-08

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5991 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5991 releases) |
| Max wakeup delay | 2.1 ms, 21% of B = 9.8 ms | 2.1 ms, 21% of B = 9.8 ms |
| Verdict against the rule (11.3 ms) | pass | pass |

Stalled windows: 10 of 6204 (10 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 9 releases are left out of the second column.

## random/r09-random-09

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5991 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5991 releases) |
| Max wakeup delay | 3.1 ms, 31% of B = 9.8 ms | 3.1 ms, 31% of B = 9.8 ms |
| Verdict against the rule (9.8 ms) | pass | pass |

Stalled windows: 7 of 6204 (7 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 9 releases are left out of the second column.

## random/r10-random-10

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6000 | 5997 |
| Misses | 0 (0% of 6000 releases) | 0 (0% of 5997 releases) |
| Max wakeup delay | 3.1 ms, 31% of B = 9.8 ms | 3.1 ms, 31% of B = 9.8 ms |
| Verdict against the rule (16.3 ms) | pass | pass |

Stalled windows: 8 of 12510 (8 flagged by a `window ... stalled=1` event, 0 by a release late by more than B with no `exhausted` event). 3 releases are left out of the second column.

## How to read this

- The headline is the all-windows column. Nothing is removed from it.
- The second column leaves out stalled windows, to show how much of a result is the hypervisor and not the scheduler. It never replaces the headline.
- A window is stalled when its `window` event says `stalled=1`, or when a release in it was late by more than B in a window with no `exhausted` event.
- The percentage next to a delay is the delay divided by B. A miss is a release that finished more than one period after its planned time.

