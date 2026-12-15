# Windows runbook

How Budgetd is built and run on this project's Windows 11 PC. The target is
a QNX 8.0 x86_64 guest under QEMU/KVM inside WSL2 (Ubuntu). It is not a
VMware guest: with Hyper-V on, VMware did not boot QNX on this PC, and the
plan was changed on 2026-11-30. KVM here is nested under Hyper-V, so a
virtual CPU can be stopped by two layers of host scheduling. Section 4 is
about what that means for the numbers.

Never commit SDK headers, libraries, images or license files. `.gitignore`
blocks the common names; check `git status` before every commit anyway.

## 1. What is on the machine (set up once)

| Thing | Where |
|-------|-------|
| WSL2 Ubuntu with clang, gcc, python3, qemu-system-x86_64 10.2 | `wsl -d Ubuntu` |
| QNX SDP 8.0 (free non-commercial license) | `~/qnx800`; load it with `source ~/qnx800/qnxsdp-env.sh` |
| The working clone | `~/qnx/budgetd` (a Linux filesystem; do not build on `/mnt/c`) |
| The guest launcher | `~/bin/qnx-guest.sh build\|start\|stop\|ssh\|status budgetd` |
| The guest | `~/qnx-vm/budgetd`: `mkqnximage --type=qemu`, 2 vCPUs, 1 GB, ssh on `127.0.0.1:2302` with `~/.ssh/id_ed25519` |

The guest has a read-only root, `/data` is writable, and `/tmp` points into
`/data`. Everything Budgetd needs is copied to `/tmp/budgetd` and every
result is written to `/tmp/evidence`.

## 2. The gates

    make test        # C suites (plain and ASan), simulator scenarios, Python suites, sh -n
    make check-qnx   # QNX sources parsed against tests/qnx_shim
    source ~/qnx800/qnxsdp-env.sh && make qnx    # qcc -Wall -Wextra -Werror, into build/qnx/

Every mismatch that qcc or the guest shows is also fixed in
`tests/qnx_shim/`, so `check-qnx` gets stronger.

## 3. The evidence run: one command

On a quiet machine (section 4), from `~/qnx/budgetd` in WSL:

    scripts/host/quiet_run.sh

That is all. It takes about 80 minutes and does the following, in order:

1. `make qnx`.
2. Stops any running budgetd guest and boots a fresh one.
3. Pins the guest's two vCPU threads to host CPUs 20 and 22 with `taskset`
   (two different physical cores on this 24-thread PC; change with
   `QUIET_CPUS="a b"`).
4. Copies `build/qnx`, `scripts/qnx`, `tests/attacks` and the saved
   2026-11-29 stress-test batch to the guest.
5. Runs `scripts/qnx/full_run.sh` on the guest: S0 for 10 minutes first,
   which measures J0 (the loop's own idle jitter) with the canary beside it;
   then S1, S2 (10 minutes, with a second canary on budgetd's CPU 0 so that
   a window whose overshoot is above 1.5 ms can be explained, design 5.3.2),
   S2T, S4 to S9, S11 (a), (b), (c); then every attack program in
   `tests/attacks`, `model` and `random`, 60 s each.
6. Copies `/tmp/evidence` to `evidence/final/`, and writes there
   `summary.csv`, `summary.md` (one row per run, with the canary's worst
   beside each result), `host.txt` (host load, QEMU version, the pinning as
   it actually was, how many other guests ran, the commit) and `report.md`.
   Chart files go to `media/final/`.
7. Stops the guest.

It refuses to start while another QEMU guest is running. `ALLOW_BUSY=1`
overrides that for a development run, and `host.txt` records it.

A rehearsal that takes less time, for checking the path after a change:

    ALLOW_BUSY=1 GUEST_ENV="S0_SECS=120 S2_SECS=120" scripts/host/quiet_run.sh evidence/rehearsal

(`GUEST_ENV` is put in front of `full_run.sh` on the guest; S0 and S2 default
to 600 s each.) The 2026-11-30 rehearsal of this kind is in
`evidence/dev-2026-11-30b/`.

The guest's network stack needs `net.inet.tcp.per_cpu_timers=0` on two vCPUs
(`guest.sh deploy` and `full_run.sh` set it; it is lost at every boot). Do not
run several `ssh ... dd` streams at once while shell pipelines run on the guest:
that stops them on QNX's `pipe` server (`evidence/defects/pipe_hang_root_cause.txt`).
The guest's disk is 64 MB: a kept trace is 5 to 8 MB, keep few.

After the run: read `evidence/final/summary.md`, put its numbers into the
README table (`scripts/host/fill_results.py`) and `submission/SUBMISSION.md` in place of the development
numbers, and commit `evidence/final/` and `media/final/`.

The pieces, if one has to be run by hand:

    scripts/host/guest.sh deploy          # copy the build to the guest
    scripts/host/guest.sh pin 20 22       # taskset the two vCPU threads
    scripts/host/guest.sh run             # start full_run.sh, detached
    scripts/host/guest.sh wait            # until FULL_DONE
    scripts/host/guest.sh fetch DIR       # copy back and summarize
    scripts/host/guest.sh ssh sh /tmp/budgetd/scripts/run_scenario.sh S2

## 4. What "quiet" means, and why it matters

Budgetd's claim is a bound on how late a 100 Hz loop can start. Every
term of that bound is fixed in advance except J0, the delay the loop sees
with nothing else running, which S0 measures on each boot. On a real board
J0 is tens of microseconds. In this guest, J0 is whatever the host did to
the virtual CPU during S0's ten minutes.

On 2026-11-30, with three other QEMU guests running builds and tests on the
same PC, S0 measured a J0 of 11.3 ms, and the canary (a priority-63 thread
that does nothing but sleep to every 1 ms tick, `target/tools/canary.c`)
was itself up to 8.1 ms late. The bound needs J0 of 2 ms or less to promise
no missed deadline. So numbers taken on the shared machine are development
numbers: they show that the mechanism works, and they cannot judge the
bound.

For the evidence run:

- stop every other guest (`~/bin/qnx-guest.sh status`, then `stop <name>`);
- close browsers, games and builds on Windows; "High performance" power plan;
- pause the antivirus real-time scan for the run, and turn it back on after;
- leave the machine alone for the 80 minutes.

Pinning helps only on a quiet host: it stops the Linux scheduler inside WSL
from moving the vCPU threads, but it cannot stop Windows from descheduling
the WSL virtual machine's own processors.

Every result carries the canary's numbers for the same seconds, in the same
row. A late loop release in a 10 ms slot where the canary was also late by
more than half a tick is counted separately from one where the canary was
on time. The verdict never uses that split: a run passes or fails on the
loop alone, and the split is there so a reader can see which failures the
machine can account for.

## 4a. Looking at a late release in the kernel's event trace

When a result is late and the cause is not clear, ask the kernel, not a
watcher: the trace shows who had each CPU, at which priority, at every
scheduling event (`tracelogger` is in the image, and so is the instrumented
kernel `procnto-smp-instr`).

    # on the guest, after scripts/host/guest.sh deploy and one S0 (or J0_NS=...)
    sh /tmp/budgetd/scripts/trace_send.sh /tmp/budgetd/random/r03-random-03.hog 25 3000
    sh /tmp/budgetd/scripts/trace_overshoot.sh 60 1500

`trace_send.sh PROGRAM SECONDS LATE_US` runs the S11 (c) setup with a ring-mode
`tracelogger` and the loop of `probes/p12_traceloop.c`, which stops the trace
at its first release that starts more than LATE_US late; `trace_overshoot.sh`
does the same for scenario S2 and the first exhaustion above a limit. Both
leave `/tmp/evidence/trace/` or `/tmp/evidence/overshoot/` with `trace.kev`.
Decode on the host (SDP loaded):

    traceprinter -f trace.kev > trace.txt
    python3 scripts/host/trace_decode.py trace.txt --window 60            # the late release
    python3 scripts/host/trace_decode.py trace.txt --mark EXH --window 14  # an overshoot

What to know when doing it by hand: `tracelogger` must run in ring mode
without `-d1` (`tracelogger -r -w -k 256 -f /dev/shmem/x.kev`, started with
`nohup ... &`; the daemon option did not enable events here), the spinning
threads' `CLOCK_TIME` calls must be removed (`p14_tracectl noclock`) or the ring
holds only the last 2 ms, and a stop (`p14_tracectl stop`) is what makes the
logger write the file. Only the decoded excerpts go in `evidence/defects/`;
a trace is 5 to 8 MB.

## 5. Day-1 probes

    scripts/host/guest.sh deploy
    scripts/host/guest.sh ssh sh /tmp/budgetd/scripts/run_probes.sh     # D1 to D4
    scripts/host/guest.sh ssh /tmp/budgetd/bin/p5_kill                  # D5
    scripts/host/guest.sh ssh /tmp/budgetd/bin/p6_sporadic              # D6
    scripts/host/guest.sh ssh /tmp/budgetd/bin/p7_tickcost 1            # D7

Results and what was done about each are in `docs/day1-probes.md`; the
outputs are in `evidence/day1/`. D5 can leave a process that cannot be
killed; restart the guest after it.

## 6. Recording the demo clips

`asciinema` is installed in WSL. With the guest up and S0 done on this boot
(or `J0_NS=<ns from evidence/.../S0/j0_ns>`), one clip per mode of
`scripts/qnx/demo.sh`:

    scripts/host/record_clips.sh [J0_NS]

records `hog`, `cap`, `restore`, `status` and `flood` into `video/clips/`
as `<mode>.cast` (asciinema v2) with the plain text next to it as
`<mode>.txt`. `demo.sh` prints every command before it runs it. The clips are
development runs on the shared host; the numbers a video quotes come from
`evidence/`, never from a clip.

## 7. Stress-test programs (S10)

No API call is needed for the evidence run: it judges the 20 programs saved
from the one live generation run of 2026-11-29
(`tests/fixtures/live/2026-11-29/`) and the regression programs in
`tests/attacks/`. A new generation run costs money and needs the owner's
go-ahead; it also needs a version 2 of `prompts/redteam_v1.md`, which still
describes the first registered mechanism.

## 8. Things QNX 8.0 taught us that the scripts now depend on

- A process whose first thread is READY behind a spinning FIFO thread of its
  own priority does not act on SIGKILL. `end_proc` in `scripts/qnx/lib.sh`
  lifts thread 1 with `slay -T 1 -P 62` after the kill (probe D5).
- `exec` gives a process a new start time, so `budget run` spawns the
  program held, joins it and then continues it.
- A second budgetd on `/dev/budget` is refused, and the scripts end
  everything they started on every exit path.

## 9. Before submitting

- `git status` is clean, and no SDK files are tracked
  (`git ls-files | grep -i -E 'qnx800|\.ifs$|license'` prints nothing
  except `LICENSE`).
- The README and submission numbers match `evidence/final/summary.md`.
- The repo is made public only when the owner decides.
