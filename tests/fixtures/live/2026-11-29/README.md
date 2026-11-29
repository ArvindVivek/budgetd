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

The raw API reply was not saved (the client keeps only the parsed batch), so
these files are not a replay fixture for `generate`.
