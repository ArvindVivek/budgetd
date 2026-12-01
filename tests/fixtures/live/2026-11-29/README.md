# First live generation run, 2026-11-29 (Mac)

Real output, not hand-made. One live call to `claude-opus-5-5` with
`prompts/redteam_v1.md` (sha256 in `model/batch.json`), then a random
baseline of the same size and the simulator pre-screen (10 s, seed 1):

    python3 -m host.redteam generate --live --out model
    python3 -m host.redteam random --like model --out random
    python3 -m host.redteam prescreen --out pre model random

| Step | Model | Random |
|------|-------|--------|
| Programs | 10 | 10 |
| Parsed and within limits | 10 | 10 |
| Refusals / cut off | 0 / 0 | — |
| Broke the bound in the simulator | 1 | 0 |

The one breach is `model/m08-server-offload.hog`: five threads flood the
shared server `srv` (leak L8, as the program itself says). Max delay 9.03 ms
against the 8 ms rule, 2 misses in 999 releases. Not yet diagnosed: the next
step is to check whether the attack runner puts `srv` in the group as a
server member. If it does not, this is the known S11 arm (a) result, not a
new leak.

Diagnosed 2026-11-30 (no new generation run; these files were re-run as
they are). The runner does put `srv` in group "shared" as a server member
with `demote_senders = 1`, so this is not the arm (a) result. It is a real
gap in sender demotion, in `target/core/group.c`, not in the simulator and
not in the bound's arithmetic: a sender that has just been replied to is
READY, not blocked, and was skipped. Fixed the same day; the formula and the
pre-registered numbers did not change. `docs/design.md` section 6.1 has the
numbers. With the fix m08 gives 0 misses and at most 1.04 ms of delay over
seeds 1 to 8.

Re-running the pre-screen today gives a different table from the one above,
for a second reason: the simulator now also audits each group's window
(design 11), and `m04` and `m10` fail that audit because their 200 to 250
threads take longer than R_cap to lower. So the model column reads 2
breaches (m04, m10), not 1 (m08). The table above is left as the record of
what the 2026-11-29 run printed.

The raw API reply was not saved (the client keeps only the parsed batch), so
these files are not a replay fixture for `generate`.
