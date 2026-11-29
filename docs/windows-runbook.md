# Windows runbook

The Windows phase only builds, runs and captures. If a step here needs a code
change, make it, then confirm the Mac gate (`make test`, `make check-qnx`)
still passes before going on. Every shim mismatch found here is fixed in
`tests/qnx_shim/` too, so the Mac check gets stronger.

Never commit SDK headers, libraries, images or license files. `.gitignore`
blocks the common names; check `git status` before every commit anyway.

## 1. Host setup (once)

1. Install QNX Software Center and QNX SDP 8.0 with a free non-commercial
   license, from myQNX.
2. Install Git for Windows (Git Bash gives `make`, `sh` and `scp`) and
   Python 3.11 or later.
3. Clone this repo to `C:\qnx\budgetd`. Do not put it inside the SDP folder.
4. Open Git Bash and load the SDP environment:
   `source ~/qnx800/qnxsdp-env.sh` (on Windows this is `qnxsdp-env.bat` from
   `cmd`; then run `bash` from that same window).
5. Check: `qcc -V` lists `gcc_ntox86_64`.

## 2. VM setup (once)

1. From Software Center, create a QNX 8.0 x86_64 VMware target image.
2. In VMware: 2 vCPUs, 2 GB RAM, "Reserve all guest memory", network NAT or
   host-only.
3. Host settings that cut down timing noise (design section 5.4):
   - Windows power plan "High performance" or "Ultimate performance";
   - close other VMs, browsers and games;
   - pause the antivirus real-time scan for the test window, and turn it back
     on after.
4. Boot, log in as root, and note the IP address (`ifconfig`).
5. Check: `uname -a` reports QNX 8.0; `pidin info` shows 2 CPUs.
6. Record the procnto options (`pidin -p procnto arg` or the build file) in
   `evidence/env.txt`: the tick (`-C`), `-U` if set, and `-P`.

## 3. Build

From the repo root in the SDP shell:

    make qnx                  # probes, budgetd, budget, loop, hog and srv
    make check-qnx            # same shim check as the Mac, as a sanity check

Outputs go to `build/qnx/`.

## 4. Day-1 probes

Copy the build and the scripts (step 6 repeats this after every rebuild),
then run all three probes:

    ssh root@<vm-ip> rm -rf /tmp/budgetd
    ssh root@<vm-ip> mkdir -p /tmp/budgetd
    scp -r build/qnx root@<vm-ip>:/tmp/budgetd/bin
    scp -r scripts/qnx root@<vm-ip>:/tmp/budgetd/scripts
    ssh root@<vm-ip> sh /tmp/budgetd/scripts/run_probes.sh
    scp -r root@<vm-ip>:/tmp/evidence/day1 evidence/

`run_probes.sh` writes each probe's output, `p1_overshoot.csv`, `env.txt`
and `failing.txt` to `/tmp/evidence/day1/`, and prints every check that did
not pass. Look each one up in
`docs/day1-probes.md` and apply its fallback before step 5. Commit
`evidence/day1/`.

If `ssh` is not available on the image, use the VMware console, and copy
files with `qconn` and the Momentics target view.

## 5. Calibrate the simulator (W3)

Put these three measured values into `host/sim/defaults.h`, then run `make test`:

- reaction cost: from D2 `reaction_walk` (fixed cost and cost per thread);
- overshoot tail: the max from D1 `overshoot` (pinned);
- J0: from S0 once it has run (step 6).

If J0 is above the pre-registered 0.2 ms, recompute B with
`budget bound --loop 10ms,1ms,<J0>` and report both values. Do not edit
section 5.3 of the design to hide the change.

## 6. Scenarios

Each scenario is one script on the VM. It writes the loop CSV, the event
log, the hog program it ran and a one-line `verdict.txt` into
`/tmp/evidence/<scenario>/` (S9 into `S9/1`, `S9/4`, `S9/16`; S11 into
`S11a`, `S11b`, `S11c`). After every rebuild, remove the old copy first so
no stale binary (budgetd, budget, loop, hog, srv or a probe) survives:

    ssh root@<vm-ip> rm -rf /tmp/budgetd
    ssh root@<vm-ip> mkdir -p /tmp/budgetd
    scp -r build/qnx root@<vm-ip>:/tmp/budgetd/bin
    scp -r scripts/qnx root@<vm-ip>:/tmp/budgetd/scripts
    ssh root@<vm-ip> sh /tmp/budgetd/scripts/run_scenario.sh S0
    ssh root@<vm-ip> sh /tmp/budgetd/scripts/run_scenario.sh S1
    ssh root@<vm-ip> sh /tmp/budgetd/scripts/run_scenario.sh S2
    ...
    ssh root@<vm-ip> sh /tmp/budgetd/scripts/run_scenario.sh S11
    ssh root@<vm-ip> sh /tmp/budgetd/scripts/collect.sh
    scp -r root@<vm-ip>:/tmp/evidence evidence/<yyyy-mm-dd>/

`collect.sh` adds `env.txt` (OS, CPUs, procnto options) and `summary.txt`
(releases, misses and longest start delay for every `loop.csv`) and prints
every verdict. It never deletes anything. S10 is not a `run_scenario.sh`
argument; it is step 7.

Order and length:

| Run | Length | Note |
|-----|--------|------|
| S0 | 10 min | first; sets J0 |
| S1 | 30 s | proves the problem |
| S2 | 10 min | the headline result |
| S3 to S9 | 1 to 3 min each | S8 restarts budgetd; S9 runs 1, 4 and 16 groups |
| S11 | 2 min per arm | (a), (b), (c) in that order |

Between runs, check that no budgetd is left running
(`pidin -p budgetd`) and that `/dev/shmem/budgetd.journal` is gone.

## 7. Red team (S10)

On the Windows host, with `ANTHROPIC_API_KEY` set in that shell only:

    python -m host.redteam generate --live --rounds 5 --per-round 10
    python -m host.redteam prescreen
    scp -r build/redteam/queue root@<vm-ip>:/tmp/budgetd/queue
    ssh root@<vm-ip> sh /tmp/budgetd/scripts/redteam_judge.sh /tmp/budgetd/queue
    scp root@<vm-ip>:/tmp/evidence/redteam.csv evidence/<yyyy-mm-dd>/
    python -m host.redteam ingest evidence/<yyyy-mm-dd>/redteam.csv

`redteam_judge.sh QUEUE_DIR` runs each `*.hog` in the folder for 60 s
under a fresh budgetd (about an hour for 50 attacks) and writes
`/tmp/evidence/redteam.csv` (`id,file,releases,misses,max_delay_ns,rule_ns,breach`)
plus per-attack logs in `/tmp/evidence/redteam/<id>/`. An attack that uses
`send` runs with the S11 arm (c) server setup.

`ingest` writes each confirmed breach to `tests/attacks/NNN.hog`. Fix the
cause on the Mac side if possible, rerun `make test`, rebuild, and run the
final judge pass over all of `tests/attacks/`:

    scp -r tests/attacks root@<vm-ip>:/tmp/budgetd/attacks
    ssh root@<vm-ip> sh /tmp/budgetd/scripts/redteam_judge.sh /tmp/budgetd/attacks Never commit the API key, and
never commit raw model responses that contain it.

## 8. Report and video

    python -m host.report evidence/ > evidence/report.md

Screenshots for the README and the video, captured with the Windows snipping
tool:

1. S1: the loop's miss counter running away.
2. S2: `budget show` and the loop's live delay staying under B.
3. S11: the three arms side by side.
4. `cat /dev/budget/hungry`.

Record the video from `docs/video-script.md` with OBS (free), at 1080p.

## 9. Before submitting

- `git status` is clean, and no SDK files are tracked
  (`git ls-files | grep -i -E 'qnx800|\.ifs$|license'` prints nothing).
- `evidence/report.md` headline numbers match the README.
- The repo is made public only when the owner decides.
