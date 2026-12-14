# Build plan

**State of the QNX phase: `docs/handoff-open-items.md`. The status sections below are in date order, newest last.**

**Status 2026-12-02: the Windows phase is finished; resume on the Mac.** The QNX work and the demo
video are done. The no-voice draft (2:55, an untracked local render) included the fixes from the
final review (`qnx-hackathon/docs/14-final-review.md`); the screenshots are regenerated from it and
`video/src/voice-timing.json` is `{}`. What remains is on the Mac: record `video/voiceover.mp3` as one
file with a pause of about 2 s between paragraphs, run `npm run render` in `video/` (see "Record and
rebuild on the Mac" in `video/README.md`), upload the video, and submit from `docs/SUBMISSION.md` (YouTube sheet in `docs/YOUTUBE.md`).

**Status 2026-12-11: the film is now "Three attacks".** It is cut from one continuous recording on the QNX 8.0 guest (`video/footage/take.mp4`, 2:36, three shells), with graphics for the metronome, the three interfaces, the full runs and the close. The draft cut runs 2:55 with a 63 % take share; `npm test` (18) and `npm run audit` pass, and the screenshots, gallery and thumbnails are rendered from it. The Mac steps are unchanged: record the voice, `npm run voice`, `npm run render` (see `video/README.md`).

**Status 2026-12-11, later: revised after the final review.** Zooms now keep column 0 in frame, the annotations are row sweeps with flush-right tags, a zoom dims the other panes, and the scoreboard note fits its card at every size. The take's cell size (22 x 48 px) is now read from xterm's size hints, and the recorded boxes are corrected to match. The closing line is new. The old tracked draft render is removed, and git ignores `video/out/`. `npm test` (18 pass) and `npm run audit` are clean; the screenshots, gallery and thumbnails are re-rendered.

**Status 2026-12-14: final film with the recorded voice, 2:54.0, 61.0 % on the take (106.2 s), 46 caption cues, -16.0 LUFS, 18/18 tests.** The numbers below are from the placeholder voice.

**Status 2026-12-12: sync and readability pass.** On the placeholder voice, each value the narration names (572, 395, none, priority 5, the window, the kill) is on screen, boxed by a row sweep and zoomed to at least 40 px when its word is spoken. To get there, the sentences now name results after they appear, the scenes have longer tails, and the zooms hold through the words. The cap sentence now says that the threads switch between priority thirty and priority five, because pane C flips between 30f and 5f several times while it is spoken. Sampled every 0.1 s of take time, pane C reads 30f at "thirty" and 5f at "five", so no freeze was needed. The cut runs 2:57.5 (177.5 s) with 438 words. `npm test` (18 pass) and `npm run audit` are clean.


Deadline: 2026-12-15, 2:00 pm ET. One builder, no target hardware.

Two phases:

- **[MAC]**: everything that can be built and tested without QNX. The
  portable core, the simulator, the red team, the report generator, the QNX
  layer (parsed against `tests/qnx_shim/`), scripts and docs. The goal is that
  the Windows phase only builds, runs and captures evidence.
- **[WIN]**: on the Windows PC with QNX SDP 8.0 and a QEMU/KVM guest inside
  WSL2 (VMware did not boot QNX here with Hyper-V on; see `windows-runbook.md`).
  Probes, real runs, evidence, video.

Every task has an acceptance check. A task is done only when its check passes
and the Mac gate is green:

    make test        # unit tests + simulator scenarios + Python tests
    make check-qnx   # QNX sources parse against the shim

Compiler flags everywhere except `target/qnx/`: `-std=c11 -Wall -Wextra
-Werror`. `target/qnx/` and `probes/` use the same warnings under the shim.

## Done (2026-11-28)

| ID | Task | Check |
|----|------|-------|
| M0 | Contract `target/include/budget.h`, platform interface `target/core/plat.h` | compiles in `make test` |
| M1 | Bound calculator `target/core/bound.c` and `tests/test_bound.c` | 10 cases pass, including the demo numbers in design 5.3 and a 2000-case fixed-point property |
| M2 | QNX shim `tests/qnx_shim/` and `make check-qnx` | 3 probe files parse; `-H` shows only shim headers |
| M3 | Day-1 probes D1 to D3 (`probes/`) | parse under the shim; check names match `docs/day1-probes.md` |

## [MAC] tasks

Order is the build order. Tasks in the same group can run in parallel.

### Status (2026-11-30, Windows machine, before any QNX work)

Gate at this date, run in WSL Ubuntu 26.04 on a Linux-filesystem clone:
`make test` gives 158/158 C test cases (12 553 checks) plain and the same
under ASan/UBSan, with clang 21 and with gcc 15; 115 Python tests OK; 4
scripts through `sh -n`; `make check-qnx` (clang only) parses 10 files.
Windows native has no C compiler: only the Python suites run there (115 OK,
1 skipped). Details and the comparison with the Mac:
`evidence/host/2026-11-30-windows-gate.md`.

What changed since 2026-11-29:

| Item | Result |
|------|--------|
| m08 (Day 0 follow-up) | Root-caused. Not a simulator bug and not the formula: sender demotion (M6) missed a sender that was READY at the instant of exhaustion. `demote_senders` now lowers every thread of every other group's members while the server group is exhausted, and a window edge hands a thread over to the group that still needs it low. Design 6.1 has the numbers and the cost. **The bound formula and the pre-registered inputs did not change; nothing was re-registered.** Simulator and fake-platform evidence only |
| M6 | Its acceptance check below ("only SEND/REPLY threads blocked on the server are demoted") is superseded by design 6.1. `tests/test_senders.c` now has 10 cases |
| Leak audit | The simulator checks each group's window against L, not just the loop's delay (design 11). `expect_leak = L` in S2 and S11 arm (c); `--hog` output has `max_leak_ns`, `leak_rule_ns` |
| gcc | The tree now builds with gcc 15 `-Werror` (7 format-truncation sites fixed). clang never reported them |
| `tests/attacks/001-late-sender.hog` | Added. Found in the simulator, not on the VM, and its header says so |

Open at that date, and what became of each (2026-12-01):

1. W1 was blocked on the SDP and a VM. Done: SDP in WSL, a QEMU/KVM guest.
2. On the VM, run S11 arm (c) with `tests/attacks/001-late-sender.hog` and
   with m08 as soon as W7 is reachable. That is the first real check of the
   6.1 fix. D3 has a single flooder and cannot show the gap.
   **Done:** S11 arm (c) 0 misses in 12 000 while (a) and (b) miss 11 908, and
   `001-late-sender` and `m08-server-offload` judged on the guest, 0 misses.
3. **Decide before W8:** an escape-type program can make the loop miss a
   deadline while inside the escape rule (design 11, "Open"; `r29` of
   `python3 -m host.redteam random --seed 20261130 --count 300`, simulator
   seed 1). Either the escape claim gets a no-miss condition it can keep, or
   the judges stop counting such a miss as a breach.
   **Done:** r29, rescan on every tick, escape rule B + 1.5 ms (design 11).
4. **Check before W7:** `scripts/qnx/run_scenario.sh` (S11) and
   `redteam_judge.sh` create "hungry" and "shared" with `-b 2ms` each and
   judge against 7.2 ms. `tests/sim/S11.scn` and the simulator's `s11c` setup
   use 0.5 ms each and B = 8 ms + J0, because two 2 ms groups have no bound
   under T = 10 ms. The scripts were not changed here (they cannot be run
   without the VM); they need the simulator's numbers.
   **Done** (`3094365`, `40b93a3`): both scripts use 500 us and the bound from
   `budget bound`.
5. m04 and m10 of the saved batch lower 200 to 250 threads in more than
   R_cap under the simulator's cost model, and budgetd logs a breach event
   every window. After D2 gives the real per-thread cost, either R_cap or a
   thread limit at admission has to follow.
   **Measured on the guest:** about 30 us + 3 us per thread, 804 us for 252
   threads, so those two programs do exceed R_cap and budgetd logs a breach;
   the loop is not late. The real problem they showed was elsewhere and is
   fixed (design 11: restore walked the thread list once per thread). R_cap
   stays at 0.5 ms as registered; the breach is the leak L2, reported.
6. The random generator writes about 1 program in 100 that `hogcheck`
   rejects (`host/redteam/gen_random.py`). **Fixed** 2026-12-01 (design 11).

### Status (2026-11-29)

Gate at this date: `make test` gives 150/150 C test cases (12 094 checks)
plain and the same under ASan/UBSan, 115 Python tests OK, 4 scripts through
`sh -n`; `make check-qnx` parses 10 files against the shim.

| ID | Status | What the check showed, and any change to it |
|----|--------|---------------------------------------------|
| M4 | done | `tests/plat_fake.c` records every call instead of following a script; tests assert on the call log (`fake_call_index`), which catches an unexpected call just as well |
| M5, M6 | done | 31 group cases and 6 sender cases in `tests/test_group.c`, `tests/test_senders.c` |
| M7 | done | 6 journal cases, plus replay cases in the group suite |
| M8 | done | `tests/test_conf.c`; `target/core/ctl.c` applies parsed lines (`tests/test_ctl.c`, 7 cases) |
| M9 | done | `tests/test_fmt.c` golden text |
| M10 | done | `tests/test_hog.c` including the 10 000-input fuzz; `build/hogcheck` |
| M11 to M16 | done | `host/sim/`, `tests/sim/S0.scn` to `S11.scn`, six simulator suites; every design 14 pass rule asserted. The simulator found that the escape allowance needs a tick (now S + P + R_cap) and that sporadic budgets are per thread (design 11) |
| M17 to M21 | done, shim only | `make check-qnx` and `check-sh` pass. Nothing is compiled with qcc yet; the APIs marked "from memory" in design 8 are the W4 risk list |
| M22 | done | fixture mode default, lazy SDK import, refusal and max_tokens handled; Python tests |
| M23 | done | golden report on `tests/fixtures/report/` |
| M24 | changed | `make test` runs every suite in one command and each suite prints its own count line; there is no single combined line |
| M25 | done | README rewritten for the formula bound, the VM disclosure and the abilities |
| M26 | done | video script and form updated for the formula bound; voice is 320 words (target about 380), tagline 150 characters (limit 200); Codelab outline needed no change |
| M27 | done | random baseline `python3 -m host.redteam random` and the model-vs-random table in `prescreen`/`compare` (plan review, 2026-11-28) |

### Group A: core policy

| ID | Task | Files | Acceptance check |
|----|------|-------|------------------|
| M4 | Fake platform: a script of clock readings, thread lists and expected calls | `tests/plat_fake.c`, `tests/plat_fake.h` | its own self-test: an unexpected call fails with the script line |
| M5 | Group state machine: ARMED, CRITICAL, DEMOTED, POLL; accounting with the `remaining / N` split; demotion; rescan; restore; bankrupt LOG/CANCEL | `target/core/group.c`, `group.h` | ≥ 25 fake-platform cases: exhaust at C, critical split at C + Bc, restore only if still at bg, escape counted, timer EAGAIN → POLL, member death mid-window, pid reuse rejected by start time |
| M6 | Sender demotion (`demote_senders`), using `plat_thread_t` state and blocked pid | `target/core/group.c` | fake cases: only SEND/REPLY threads blocked on the server are demoted; threads in no group are never touched |
| M7 | Journal logic (write before demote, delete after restore, replay on start) | `target/core/journal.c` | fake cases: replay restores only matching `(pid, start_time)` still at bg |
| M8 | Config and text-command parser | `target/core/conf.c` | table tests: every line in design 7.3 parses; ≥ 15 bad inputs give EINVAL with a column number |
| M9 | Text formatter for `cat` and event lines | `target/core/fmt.c` | golden test equal to design 7.4 byte for byte |
| M10 | Hog-language parser and safety limits | `target/core/hog.c`, `target/tools/hogcheck.c` (host build) | grammar tests from design 10; every limit rejected; fuzz 10 000 random inputs without a crash under `-fsanitize=address,undefined` |

### Group B: simulator

| ID | Task | Files | Acceptance check |
|----|------|-------|------------------|
| M11 | Scheduler model: CPUs, FIFO priorities, runmask, tick, CPU clocks, CPU-time timers checked on ticks, one timer per clock | `host/sim/sched.c` | unit tests: a 2 ms CPU timer fires between 2 ms and 2 ms + P; second timer EAGAIN |
| M12 | Message passing with priority inheritance and fixed-priority channels | `host/sim/msg.c` | unit test: server runs at the sender's priority until reply |
| M13 | Hog executor in the simulator | `host/sim/hog_exec.c` | each statement has a test; `spawn prio`, `fork`, `setprio`, `send` behave as designed |
| M14 | `plat_sim.c`: the real core on the simulator, with reaction cost per `SchedSet` | `host/sim/plat_sim.c` | S2 in the simulator: 0 misses, max delay ≤ B (from the formula and the simulator's own J0) |
| M15 | Scenario runner S0 to S11, CSV in the target loop format | `host/sim/scenarios.c`, `tests/sim/*.scn` | every pass rule from design 14 asserted in `make test`; S1 and S11 (a), (b) must fail as predicted |
| M16 | Attack regression runner over `tests/attacks/*.hog` | `host/sim/attacks.c` | runs inside `make test`; an empty folder passes |

### Group C: QNX layer (parsed on the Mac)

| ID | Task | Files | Acceptance check |
|----|------|-------|------------------|
| M17 | Shim additions: `sys/dispatch.h`, `sys/iofunc.h`, `sys/resmgr.h`, `sys/resource.h`, `sys/siginfo.h` | `tests/qnx_shim/` | each prototype cites its doc page in a comment |
| M18 | `plat_qnx.c`: every `plat_ops_t` call | `target/qnx/plat_qnx.c` | `make check-qnx` passes; every call matches design 8 |
| M19 | Resource manager and main loop | `target/qnx/resmgr.c`, `main.c`, `budget_devctl.h` | `make check-qnx`; read, write and devctl handlers route to the core functions already tested |
| M20 | Tools: `budget` CLI, `loop`, `hog`, `srv` | `target/tools/` | `make check-qnx`; the CLI argument parser is portable and unit-tested on the Mac (every example in design 7.5) |
| M21 | VM scripts: `run_probes.sh`, `run_scenario.sh <S>`, `redteam_judge.sh`, `collect.sh` | `scripts/qnx/` | `sh -n` passes; each writes into `evidence/<date>/<scenario>/` |

### Group D: host tools

| ID | Task | Files | Acceptance check |
|----|------|-------|------------------|
| M22 | Red-team client: prompt file, fixture mode default, live mode with `--live` and `ANTHROPIC_API_KEY`, default model `claude-opus-5-5` | `host/redteam/`, `prompts/redteam_v1.md`, `tests/fixtures/redteam/` | Python tests in fixture mode: response parsed, every program goes through `hogcheck`, pre-screen queue written |
| M23 | Report generator: CSV and event logs → `evidence/report.md` with the all-windows and non-stalled columns | `host/report/` | golden test on a fixture run; stalled windows counted separately |
| M24 | `make test` runs C unit tests, simulator scenarios, attacks and Python tests in one command, with one summary line | `Makefile` | the summary line shows real counts |

### Group E: docs and submission

| ID | Task | Check |
|----|------|-------|
| M25 | README for judges: what it is, the honest map, how to run, results table placeholder | links resolve |
| M26 | Video script, submission form draft, Codelab outline (backup) | under the field limits in `SUBMISSION.md` |

## [WIN] tasks

| ID | Task | Acceptance check |
|----|------|------------------|
| W1 | Set up SDP 8.0 and the QEMU/KVM guest (2 vCPUs) per `windows-runbook.md` | `uname -a` on the guest shows QNX 8.0; `make qnx` builds the probes |
| W2 | Run D1 to D3, commit `evidence/day1/` | each check PASS, or its fallback applied and committed |
| W3 | Put measured R, overshoot and J0 into the simulator defaults and rerun `make test` | Mac gate green with real numbers |
| W4 | Build budgetd and tools with `qcc`; fix anything the shim missed | builds with `-Wall -Wextra -Werror`; every fix also lands in the shim |
| W5 | S0 (10 min), then S1, S2 (10 min) | S2: 0 misses, max delay ≤ B, R ≤ R_cap every time |
| W6 | S3 to S9 | each pass rule from design 14, or the failure in the report |
| W7 | S11 arms (a), (b), (c) | (a) and (b) fail as predicted; (c) passes |
| W8 | S10: red team, 50 attacks (live mode), judged on the VM; breaches saved to `tests/attacks/` | final run has 0 unexplained breaches |
| W9 | Report: `host/report` over all evidence; screenshots; record the video | report has both columns; video under 3 minutes |
| W10 | Submit by 2026-12-14 (one day of slack) | form complete, repo public only when the owner decides |

Status (2026-11-30, end of the QNX phase; numbers are development numbers
from a shared host unless a row says `evidence/final/`):

| ID | Status | Evidence |
|----|--------|----------|
| W1 | done | SDP 8.0 in WSL, guest `~/qnx-vm/budgetd` (QEMU/KVM, 2 vCPUs), `make qnx` builds with `-Werror` |
| W2 | done | D1 to D7 in `evidence/day1/` and `docs/day1-probes.md`; D1 `overshoot` failed and led to the second registration (design 5.3.1); D6 removed sporadic mode |
| W3 | done | measured fixed and per-thread costs are in `cfg_defaults` of `host/sim/scenarios.c` (see the handoff file, item m04/m10) |
| W4 | done | budgetd and the tools build with qcc; every shim mismatch was fixed in `tests/qnx_shim/` |
| W5 | development pass done | S0, S1, S2 (10 min in `evidence/dev-2026-11-30/`) |
| W6 | development pass done | S2T, S4 to S9, with S3 retired; S4 reworked so that it exercises the rescan; S9 at 1, 4 and 16 groups |
| W7 | done | S11 (a) and (b) fail, (c) passes, on the guest |
| W8 | development pass done | the saved 2026-11-29 batch (10 model programs and 10 random ones) and 2 regression programs judged on the guest; no live generation run (needs the owner's go-ahead and money) |
| W9 | clips and chart data recorded | `video/clips/`, `media/`; the animated video is built later |
| W10 | with the owner | `docs/SUBMISSION.md` is ready except for the video URL |

Status (2026-12-01, end of the Windows phase): the quiet-machine run is done
(`evidence/final/`, commit `e99e5b3`, `scripts/host/quiet_run.sh`, about 62
minutes, no other guest). W5 to W9 are done on it: S0 J0 = 4.54 ms, S1 2909 of
3000 missed, S2 0 of 60 000 (longest delay 1.39 ms), S11 (a) and (b) fail and (c)
passes (0 of 12 000), S2T 13 of 12 000 (FAIL against its own rule), S4 to S7 and
S8 pass, S9 1.40%, 2.07%, 4.75% of one CPU, the 3 regression programs and the 10
+ 10 attack programs pass. The three defects that were open on the morning of
2026-12-01 are closed in `evidence/defects/` and `docs/handoff-open-items.md`
section 3. W10 is the owner's. Clips are re-recorded in `video/clips/` (same
day, same build) and the narration is in `docs/voiceover-script.md`.

Counts: 28 [MAC] tasks (M0 to M27): 27 done and M24 done with a changed
check; 10 [WIN] tasks: W1 to W9 done, W10 with the owner.

## Schedule

| Dates | Work |
|-------|------|
| Nov 28 | M0 to M3 (done), all docs |
| Nov 29 to Dec 2 | Groups A and B (core and simulator) |
| Dec 3 to Dec 5 | Groups C and D |
| Dec 6 | M25, M26; full Mac gate |
| Dec 7 to Dec 8 | W1 to W4 |
| Dec 9 to Dec 11 | W5 to W8 |
| Dec 12 to Dec 13 | W9 |
| Dec 14 | W10, a day early |

## Cut list, if time runs short

Cut in this order: `bankrupt=kill`, the S9 16-group run, `budget suggest`,
mutex statements in the hog language, and live red-team rounds beyond 50.
Never cut: S2, S11, the pre-registered bound, or the honest map.
