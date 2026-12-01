# Handoff: where the QNX phase stands (2026-11-30, late evening)

Written for an agent with no other context. Read this file, then
`docs/windows-runbook.md`. Everything said here was verified by running it
unless it says "inferred".

## 0. The setup in ten lines

- Work in WSL Ubuntu, user `arvind`, clone `/home/arvind/qnx/budgetd`
  (branch `main`, pushed to `origin`). A second clone on Windows at
  `C:\Users\arvin\Documents\Hackathons\QNX Global Hackathon 2026\budgetd`
  only needs `git pull` at the end.
- Target: QNX 8.0 guest under QEMU/KVM inside WSL2 (nested under Hyper-V).
  `~/bin/qnx-guest.sh start budgetd 2302`, `stop budgetd`, `status`.
- **Guest state now: stopped.** Nothing of budgetd's is running. Other
  agents' guests (ntoflame, scratch) may be running; do not touch them.
- SDP: `source ~/qnx800/qnxsdp-env.sh`. Gates: `make test` (157/157 C cases
  plain and ASan, 115 Python tests, check-sh 7 scripts), `make check-qnx`
  (14 files), `make qnx`.
- Host helper: `scripts/host/guest.sh deploy|pin|run|wait|fetch DIR|ssh CMD`.
  One-command evidence run: `scripts/host/quiet_run.sh`.
- Files edited from Windows over `\\wsl.localhost\...` become root-owned in
  WSL. Fix with `wsl -d Ubuntu -u root -- chown -R arvind:arvind /home/arvind/qnx/budgetd`
  before building. Private scratch: `/home/arvind/scratch/budgetd` (has
  `run.sh`, a wrapper that chowns and then runs a script as arvind).
- In Git Bash heredocs, `\\n` and `\1` inside Python or sed text get eaten.
  Put scripts in files with the Write tool instead.
- Commits: identity ArvindVivek `<18371231+ArvindVivek@users.noreply.github.com>`,
  every message ends with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
  Never commit SDK files. No PR, no visibility change, no API call.
- Owner's rule: nothing is left open at the finish, except the
  quiet-machine evidence run, which the coordinator does.

## 1. Latest result per scenario

All from the pass of 2026-11-30 at commit `40b93a3` (plus the S9 budget
edit, section 2), copied to `evidence/dev-2026-11-30/` (files over 1 MB are
gzipped; `summary.md` and `summary.csv` are the table; `host.txt` is the
host state; `full.log` is the run's own output). **Development numbers.**
Three other QEMU guests were running on the PC. S0 measured J0 = 56.0 ms
with the priority-63 canary itself 61.8 ms late, so every pass rule computed
from J0 is far too loose and no verdict below says anything about the
bound. They show whether the mechanism works.

| Scenario | Result | Log |
|----------|--------|-----|
| S0 loop alone, 10 min | 60 000 releases, 51 misses, longest start delay 55.99 ms, p99 1.12 ms; canary worst 61.8 ms, 3351 ticks slept through. This is the host | `S0/` |
| S1 hog, no budgetd | 2909 of 3000 missed, as expected | `S1/` |
| S2 8-thread hog capped 2 ms/10 ms, 10 min | 302 misses, longest 176.9 ms, p99 3.89 ms. 306 of the 307 late releases are in 10 ms slots where the canary was late too; the last one is inside a burst where budgetd's own window events were 9 to 70 ms late (vCPU 0 stalled). Exhausted events: overshoot p50 0.89 ms, p99 1.30 ms; reaction p50 112 us, p99 579 us | `S2/` |
| S2T same under `budgetd -m timer` (first registered mechanism) | 7 misses in 12 000, longest 9.75 ms; overshoot p50 1.92 ms, p99 3.16 ms, max 9.1 ms. 5 of 7 late releases with the canary late, 2 with it on time | `S2T/` |
| S3 | retired: sporadic mode removed (section 2) | `evidence/day1/p6_sporadic.txt` |
| S4 50 threads at priority 40 | 1 miss (canary late in that slot), longest 8.03 ms, p99 0.24 ms; 0 escape events (see item S4 below) | `S4/` |
| S5 10 forked children | 0 misses, longest 0.64 ms; 11 join events (children joined as `kind=child`), 6001 exhausted events | `S5/` |
| S6 bursts across window edges | 0 misses, longest 1.27 ms | `S6/` |
| S7 `-m timer`, hog holds its own CPU timer | 0 misses, longest 1.29 ms | `S7/` |
| S8 kill -9 budgetd while lowered, restart | PASS: 6 hog threads at priority 5 after the kill, journal replay restored 6, 0 at priority 5 after the restart | `S8/` |
| S9 1 group | 0 misses, longest 1.11 ms; budgetd used 1.20 s of CPU in about 55 s (2.2% of one CPU) | `S9/1/` |
| S9 4 groups | 605 misses, longest 19.3 ms (4 groups of 5 ms in 100 ms: the bound for that setup is above T, so misses are expected; S9 measures budgetd's cost, not the loop) | `S9/4/` |
| S9 16 groups | did not run: admission refused the 14th group (section 2) | `full.log` |
| S11 (a) cap the hog only | 11 908 of 12 000 missed: fails as predicted | `S11a/` |
| S11 (b) cap the server too | 11 908 of 12 000 missed: fails as predicted | `S11b/` |
| S11 (c) plus sender demotion | 0 misses in 12 000, longest 0.58 ms | `S11c/` |
| Attacks (`tests/attacks`, saved `model`, `random`) | not run in this pass (stopped for the handoff). A 5 s trial of `redteam_judge.sh` over `tests/attacks` worked: both programs 0 misses | section 2 |

Void, do not quote: an earlier pass the same evening (S2 "0 misses, 4.86 ms",
S2T "4 misses, 12.9 ms", S3 "11 907 of 12 000", S8 "restored 0"). A budgetd
left over from a script that had died was serving `/dev/budget` during that
whole pass, so those runs talked to an old build. Fixed in `477e5d7` and
`fdd9719`. The S3 result was reproduced in substance by probe D6.

## 2. Open items

### S3 / sporadic mode: done (`7c8fcfa`, `7a88480`)

Learned: `SchedSet(pid, tid, SCHED_SPORADIC)` from another process works,
but the budget is per thread and each thread gets about one 1 ms tick per
period however small its budget. Probe D6 (`probes/p6_sporadic.c`,
`evidence/day1/p6_sporadic.txt`): one thread with 2 ms/10 ms took about 28%;
eight threads with 2 ms each starved a priority-20 witness; eight threads
with 250 us each still took about 73%. A whole-process cap cannot be built on
it, so the mode was removed from core, CLI, simulator, tests and docs
(`--sporadic` and `mode=sporadic` are now errors). Design 4 and
`docs/day1-probes.md` D6 have the text.
Next step: `README.md` line 84 ("`--sporadic` uses...") and
`docs/build-plan.md` lines 95 and 161 still mention it; remove them in the
README/build-plan rewrite below.

### S8: done (`fdd9719`)

1 s window, 100 ms budget, kill only after `/dev/budget/hungry` says
`state=demoted`. Passed as in the table. Design property to state in the
README: after a crash and restart the journal restores priorities, but the
groups are not recreated, so the program runs uncapped until someone
creates the group again (fail open).

### S9 at 16 groups: fix written, not yet run or committed

`scripts/qnx/run_scenario.sh` S9 now creates groups with `-b 2ms` (L = 3.5
ms in 100 ms, 56% for 16 groups) instead of `-b 5ms`, whose 14th group the
admission check refused. The edit is in the working tree (commit it with the
handoff commit if not already in). Next step:

    source ~/qnx800/qnxsdp-env.sh && make qnx
    ~/bin/qnx-guest.sh start budgetd 2302
    scripts/host/guest.sh deploy
    scripts/host/guest.sh ssh 'S0_SECS=30 sh /tmp/budgetd/scripts/run_scenario.sh S0'
    scripts/host/guest.sh ssh 'sh /tmp/budgetd/scripts/run_scenario.sh S9'

Expect three verdict lines (1, 4, 16 groups). budgetd's CPU cost is
`utime` in `S9/<n>/budgetd_times_end.txt` minus `budgetd_times_start.txt`
over 50 s. `host/report/qnxrun.py` does not read those two files yet; add
two columns or a line per S9 run to `summary.md`.

### S5 hog-log check: done

The suspicion was that the forked children never ran (longest delay only
0.64 ms). They did: `S5/events.log` has 11 `event=join` lines with
`kind=child` and 6001 `exhausted` events.

### S4: escape events are 0 (new, not yet explained)

`spawn 50 prio 40` produced 50 demotions per window and no `escape` event in
either pass. Inferred, not checked: the 50 threads are created once at
start, before the first exhaustion, so no rescan ever finds a new thread
above the background priority, and S4 as written does not exercise the
rescan. Next step: read `S4/show.txt` and `pidin` output for the thread
priorities (is 40 really set?), then change the S4 hog so threads keep
being created while the group is lowered, e.g.
`repeat forever { spawn 5 prio 40 { spin 3ms }; sleep 20ms }`, rerun, and
expect `escapes > 0` in `group_end.txt` and 0 misses against the escape
rule.

### Mechanism re-registration wording: design done, README and submission not

One commit, `1dd7cec` ("Register the bound again: read CPU clocks on every
tick, not a kernel timer"), made before any scenario ran on QNX. Design
5.3.1 describes it. Facts to state openly in `README.md` and
`docs/submission-form.md` (both still describe the kernel timer and still
say VMware):

- First registration (`8751de4`): a kernel CPU-time timer per member,
  L = C + Bc + P + R_cap, B = J0 + 7 ms.
- Why it failed on QNX 8.0: probe D4 (`evidence/day1/`), 300 trials at each
  of 4 budgets: the process CPU-time timer fired up to 2.58 ms late and
  failed the 1.5 ms limit at 3 of 4 budgets; reading the clock on every tick
  was at most 1.03 ms late. Scenario S2T on the guest (development run):
  7 misses in 12 000, longest start delay 9.75 ms, overshoot p99 3.16 ms
  against 1.30 ms for tick polling in S2. Do not quote "4 misses, 12.9 ms":
  that came from the void pass.
- What replaced it: budgetd reads every member's CPU clock on every tick.
  Same formula and same B for the default mode; the kernel timer remains as
  `budgetd -m timer` with one more tick in L (rule J0 + 9 ms, S7).
- The honest caveat already in design 5.3.1: "one tick for the new poll" is
  a claim made after seeing D4.

### r29: done (`b5cc6a5`; core lines went in with `d9e5a21`, `3ed33e0` by mistake, said so in `b5cc6a5`)

A lowered group is rescanned on every tick instead of every W/2. Escape
allowance 6.5 ms to 1.5 ms; escape rule B + 1.5 ms; no miss from one escape
while J0 is 0.5 ms or less. Simulator: 760 runs, 0 misses
(`evidence/host/2026-11-30-r29-rescan-every-tick.jsonl`). Cost measured on
QNX in S9/1: budgetd used 2.2% of one CPU with one group (higher than the
0.3% design 11 estimated from D2; correct that sentence in design 11 with
the S9 numbers once S9 has run with 1, 4 and 16 groups). Not covered and
said so in design 11: a program that escapes again every tick gets the
allowance per escape caught. `prompts/redteam_v1.md` still describes the
first registration and S = 5 ms; it is kept as the record of the saved batch.

### Script / simulator budget mismatch: done (`3094365`, `40b93a3`)

`run_scenario.sh` and `redteam_judge.sh` share `scripts/qnx/lib.sh`. S11 and
every `send` attack use "hungry" and "shared" at 500 us each, as the
simulator and design 5.3 do, and every rule comes from `budget bound` on the
guest with the J0 that S0 wrote. Verified on the guest: with J0 = 1 ms,
`budget bound` gave B = 9 ms and escape rule 10.5 ms for the S11 setup.

### m08 on-guest check (item 1 of the brief): partly done

Done: S11 arm (c) with two senders passed (0 misses in 12 000, longest
0.58 ms) while arms (a) and (b) failed, so the fix of design 6.1 (a
replied-to sender is READY and is lowered too) holds on QNX 8 for the S11
flood. A 5 s trial of `tests/attacks/001-late-sender.hog` under the s11c
setup: 500 releases, 0 misses.
Not done: the 60 s runs of `001-late-sender.hog` and
`m08-server-offload.hog` (five senders). Next step, guest up and S0 done:

    scripts/host/guest.sh ssh 'sh /tmp/budgetd/scripts/redteam_judge.sh /tmp/budgetd/attacks attacks'
    scripts/host/guest.sh ssh 'sh /tmp/budgetd/scripts/redteam_judge.sh /tmp/budgetd/model model'

Read `/tmp/evidence/attacks.csv` and `model.csv` (columns in the script
header). Expect `breach=0` for both programs on a quiet host; on the shared
host compare with the canary columns.

### m04 / m10 (200 to 250 threads, reaction above R_cap in the simulator): not measured on QNX

The measurement is the `model` judge run above. For `m04` and `m10` read
`max_reaction_us` and the count of `breach` events:

    python3 -m host.report.qnxrun evidence/<dir>     # summary.csv has max_reaction_us, breach_events per run

State the result as a measured property: reaction for N threads on QNX, and
whether it is above R_cap = 500 us. Then W3: put the measured fixed cost and
per-thread cost into `cfg_defaults` in `host/sim/scenarios.c`
(`pulse_cost_ns`, now 20 us, and `call_cost_ns`, now 3 us), rerun
`make test`. Known so far from S2: reaction p50 112 us, p99 579 us with 10
threads on the loaded host (the p99 is host noise; the idle-host smoke test
earlier gave 50 to 125 us).

### One-command quiet run: written, committed (`fdd9719`), not yet run end to end

`scripts/host/quiet_run.sh [OUT_DIR]`: make qnx, fresh guest, taskset the
two vCPU threads to host CPUs 20 and 22, deploy, `full_run.sh` (S0 first),
fetch to `evidence/final/`, `summary.md`, `host.txt`, `report.md`, chart
CSVs in `media/final/`, stop the guest. Refuses to start if another QEMU
guest runs (`ALLOW_BUSY=1` overrides). Its parts (`guest.sh deploy`, `pin`,
`run`, `fetch`) were each used tonight; the wrapper itself has only been
through `bash -n`. Next step: run it once with `ALLOW_BUSY=1` to prove the
whole path, fix what breaks, then the coordinator runs it on a quiet
machine. `docs/windows-runbook.md` section 3 documents it.

## 3. Not started

| Item | What is needed |
|------|----------------|
| `README.md` | Rewrite status, mechanism (tick polling, not kernel timer), QEMU/KVM instead of VMware, results table from `evidence/` labelled as development numbers until `evidence/final/` exists, remove `--sporadic`, add the S8 fail-open property |
| `docs/submission-form.md` | Every Devpost field without brackets; same facts as the README; the re-registration told openly |
| `docs/voiceover-script.md` | New file, 390 to 420 words, timed per scene (problem; live demo on QNX; real result; what is QNX-specific; measured numbers). Rules in the planning repo's `docs/12-final-state.md`: conversational, opens with a person or a moment, full sentences, smooth transitions, no slogans; numbers only from `evidence/` |
| `video/clips/` | `asciinema` 2.4.0 is installed in WSL. With the guest up and S0 done: `asciinema rec -c "scripts/host/guest.sh ssh sh /tmp/budgetd/scripts/demo.sh cap" video/clips/cap.cast`, the same for `flood`; save the plain text beside each. `scripts/qnx/demo.sh` is written and parses but has never been run |
| `docs/build-plan.md` | Status of W1 to W10 and the VMware wording. W1, W2, W4 done; W5 to W7 run as development passes; W3, W8 to W10 open |
| `docs/design.md` | Section 8 "Checked" column and section 11 against what ran on QNX; the 0.3% sentence (r29 above) |
| `docs/video-script.md` | Old storyboard, still says VM; replace by or point to the voiceover script |
| Windows clone | `git pull` in `C:\Users\arvin\Documents\Hackathons\QNX Global Hackathon 2026\budgetd` |

## 4. Things QNX 8.0 showed that the code now depends on

- The process CPU-time timer is up to 2.58 ms late; tick polling is not (D4).
- SIGKILL is not acted on while thread 1 is READY behind an equal-priority
  spinning FIFO sibling; `slay -f -T 1 -P 62 <pid>` after the kill frees it
  (D5, `end_proc` in `lib.sh`).
- `exec` changes the process start time, so `budget run` uses `posix_spawnp`
  with `POSIX_SPAWN_HOLD`, joins, then `SIGCONT` (`d9e5a21`).
- A stall of vCPU 0 (where budgetd runs) lets the hog overrun on vCPU 1 and
  the canary on vCPU 1 does not see it. The `window` events' `late_us` and
  `stalled=1` do. `host/report/qnxrun.py` splits late releases by the canary
  only; joining with the window events is done by hand in
  `scripts/host/window_join.py RUN_DIR` (gunzip the run's files first) and should move into `qnxrun.py`.
