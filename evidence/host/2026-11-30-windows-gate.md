# Host gate on the Windows machine, 2026-11-30

Not VM evidence. No QNX SDP and no VMware guest existed on this machine when
this was written, so nothing here ran on QNX. It records what the host test
gate gives on Windows and in WSL, next to the Mac numbers from 2026-11-29,
and the simulator numbers behind the sender-demotion fix (design 6.1).

Everything below was run, not inferred, unless a line says otherwise.

## Machines

| | Mac (2026-11-29, from `docs/build-plan.md`) | WSL on Windows | Windows native |
|---|---|---|---|
| OS | macOS | Ubuntu 26.04.1 LTS, kernel 6.6.87.2-microsoft-standard-WSL2 | Windows 11 Home 10.0.26300 |
| C compiler | Apple clang | clang 21.1.8 and gcc 15.2.0 | none on PATH (no gcc, clang, cl or make) |
| Python | python3 | 3.14.4 | 3.12.1 |

The WSL runs used a copy of the tree on the Linux filesystem (`/srv/qnx`),
not `/mnt/c`.

## Gate at commit ddd25c1 (the tree as the Mac left it)

| Step | Mac | WSL clang 21 | WSL gcc 15 | Windows native |
|------|-----|--------------|------------|----------------|
| C suites, plain | 150/150 cases, 12 094 checks | 150/150, 12 094 checks, 0 failed | does not build | not run: no C compiler |
| C suites, ASan/UBSan | same | 150/150, 12 094 checks, 0 failed | does not build | not run |
| Python suites | 115 OK | 115 OK | not reached | 115 run, OK, 1 skipped |
| `check-sh` | 4 scripts | 4 scripts | not reached | 4 scripts pass `sh -n` under Git Bash (run by hand, no make) |
| `check-qnx` | 10 files | 10 files | not applicable (see below) | not run |

Differences from the Mac:

- **gcc did not build the tree.** `make test CC=gcc` stopped on six
  `-Werror=format-truncation` errors in `host/sim/attacks.c` and
  `host/sim/scenarios.c`, and after those were fixed on a seventh in
  `tests/test_group.c` that only the ASan build reports. clang has no such
  warning, so the Mac never saw them. qcc is gcc-based, so this mattered for
  W4. All seven are fixed (lengths made explicit; no behaviour change).
- **`make check-qnx` needs clang.** It passes `-nostdlibinc`, which gcc does
  not have. Not changed.
- **Windows native has no C toolchain**, so only the Python suites and the
  shell syntax check run there. The one skipped Python test is
  `test_redteam_random.RandomGeneratorTest.test_programs_pass_the_real_hogcheck_when_it_is_built`,
  which needs `build/hogcheck`. Nothing was installed to change this; WSL is
  the place to run the gate on this machine.
- With clang the counts are identical to the Mac's.

## Gate after the 2026-11-30 changes

| Step | WSL clang 21 | WSL gcc 15 | Windows native |
|------|--------------|------------|----------------|
| C suites, plain | 158/158 cases, 12 553 checks, 0 failed | 158/158, 12 553 checks, 0 failed | not run |
| C suites, ASan/UBSan | 158/158, 12 553 checks, 0 failed | 158/158, 12 553 checks, 0 failed | not run |
| Python suites | 115 OK | 115 OK | 115 run, OK, 1 skipped |
| `check-sh` | 4 scripts | 4 scripts | 4 scripts (by hand) |
| `check-qnx` | 10 files | not applicable | not run |

Eight new cases: five in `tests/test_senders.c` (one old case replaced), four
in `tests/sim/test_attacks.c`. Run against the old `target/core/group.c`,
nine cases fail (149/158), so they do test the fix.

## m08: what the numbers say

Question from 2026-11-29: red-team program `m08-server-offload` gave 9.03 ms
against the 8 ms rule in the simulator. A gap in the bound, or a simulator
bug?

Neither. The simulator's runner was right (the flooded server is a server
member of the capped group "shared", with `demote_senders = 1`), and the
formula is right. The mechanism that is supposed to keep the server's work
inside L was wrong: it lowered only senders blocked on the server at the
instant of exhaustion and missed a sender that had just been replied to.
`docs/design.md` section 6.1 has the full account. The formula and the
pre-registered inputs did not change.

Simulator, 10 s per run. "Before" is commit ddd25c1's `group.c` under
today's simulator; "after" is today's tree. B = 8 ms, L = 2 ms per group
unless a program is escape-type.

Reproductions, seeds 1 to 8 (first version of the audit for the "before"
window column):

| Program | Before: worst delay | Before: misses | Before: worst window above the loop | After: worst delay | After: misses | After: worst window |
|---------|--------------------|----------------|--------------------------------------|--------------------|---------------|---------------------|
| one sender (`send srv forever 2ms`) | 1.026 ms | 0 | 1.478 ms | 1.026 ms | 0 | 1.480 ms |
| two senders (`tests/attacks/001-late-sender.hog`) | 6.023 ms | 0 | 6.977 ms on all 8 seeds | 1.029 ms | 0 | 1.480 ms |
| m08 (five senders) | 16.026 ms | 2 on all 8 seeds | 9.997 ms on all 8 seeds | 1.038 ms | 0 | 1.486 ms |

Out of phase (group "shared" created 1 to 9 ms after "hungry", m08 and a
program that both floods and spins, seeds 1 to 3, 3 s, 54 runs, after the
fix): 0 misses, worst delay 1.038 ms, worst window 1.165 ms.

Wider runs, programs counted as a breach by `simrun --hog` on at least one
seed:

| Set | Programs | Seeds | Before | After | What is left after |
|-----|----------|-------|--------|-------|--------------------|
| saved 2026-11-29 batch (10 model, 10 random) | 20 | 1 to 8 | 3 (m04, m08, m10) | 2 (m04, m10) | reaction over R_cap, logged by budgetd itself; loop not late |
| `random --seed 20261130 --count 300` | 297 run, 3 rejected by the parser | 1, 2 | 6 | 1 (r29) | 1 miss inside the escape rule; open, see design 11 |
| `random --seed 4242 --count 500` | 496 run, 4 rejected | 1 | 3 | 0 | |

Worst case before the fix in these runs: 997 misses in 999 releases (r35 of
the 300 batch, a send flood). No API call was made for any of this; the
model programs are the ones saved on 2026-11-29.

## Not verified

- That QNX 8.0 behaves as the simulator does here: a client that has just
  been replied to is READY behind the server at equal priority, and its next
  send lifts the server again. This follows the QNX documentation on
  priority inheritance but has not run on a VM. S11 arm (c) with
  `tests/attacks/001-late-sender.hog` is the check.
- The cost of lowering 200 or more threads (m04, m10). The simulator's
  per-call cost is a placeholder until probe D2.
- Anything built with qcc.
