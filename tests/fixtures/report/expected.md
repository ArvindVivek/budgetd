# Scenarios S2 and S4 (this run had stalled windows)

All numbers come from a QNX 8.0 guest under QEMU/KVM inside WSL2 on a Windows 11 PC, measured against our own pre-registered bound; they are not QNX performance claims.

Date: 2026-12-02. Source: QNX 8.0 VM. Wakeup bound B: 7.2 ms (computed before the run).

## Headline (all windows)

| Scenario | Misses | Max wakeup delay | Rule | Verdict |
|---|---|---|---|---|
| S2 | 2 (17% of 12 releases) | 12.0 ms, 167% of B = 7.2 ms | 7.2 ms, 100% of B | FAIL |
| S4 | 0 (0% of 6 releases) | 6.5 ms, 90% of B = 7.2 ms | 12.7 ms, 176% of B | pass |

## S2: A busy neighbor with a 2 ms budget in every 10 ms window

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 12 | 10 |
| Misses | 2 (17% of 12 releases) | 0 (0% of 10 releases) |
| Max wakeup delay | 12.0 ms, 167% of B = 7.2 ms | 8.0 ms, 111% of B = 7.2 ms |
| Verdict against the rule (7.2 ms) | FAIL | FAIL |

Stalled windows: 2 of 12 (1 flagged by a `window ... stalled=1` event, 1 by a release late by more than B with no `exhausted` event). 2 releases are left out of the second column.

## S4: New threads started at a high priority while the group is lowered

| | All windows | Windows not flagged as stalled |
|---|---|---|
| Releases | 6 | 6 |
| Misses | 0 (0% of 6 releases) | 0 (0% of 6 releases) |
| Max wakeup delay | 6.5 ms, 90% of B = 7.2 ms | 6.5 ms, 90% of B = 7.2 ms |
| Verdict against the rule (12.7 ms) | pass | pass |

Stalled windows: 0 of 6.

## How to read this

- The headline is the all-windows column. Nothing is removed from it.
- The second column leaves out stalled windows, to show how much of a result is the hypervisor and not the scheduler. It never replaces the headline.
- A window is stalled when its `window` event says `stalled=1`, or when a release in it was late by more than B in a window with no `exhausted` event.
- The percentage next to a delay is the delay divided by B. A miss is a release that finished more than one period after its planned time.
