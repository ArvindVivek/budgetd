#!/bin/bash
# quiet_run.sh - the evidence run on a quiet machine, as one command.
#
#   scripts/host/quiet_run.sh [OUT_DIR]
#
# Run it in WSL Ubuntu from the repo root, with every other QEMU guest
# stopped and nothing heavy running on Windows. It takes about 80 minutes:
#
#   1. builds budgetd, the tools and the probes with qcc (make qnx);
#   2. boots a fresh budgetd guest (~/bin/qnx-guest.sh, QEMU/KVM, 2 vCPUs);
#   3. pins the two vCPU threads to two host CPUs with taskset
#      (QUIET_CPUS, default "20 22": two different cores, away from CPU 0);
#   4. copies the build to the guest and starts scripts/qnx/full_run.sh:
#      S0 first (it measures J0, the guest's own idle jitter, and the canary
#      runs next to it), then every scenario, then the attack programs;
#   5. copies /tmp/evidence back to OUT_DIR (default evidence/final), writes
#      summary.csv, summary.md, host.txt and report.md there, and the chart
#      files into media/final/;
#   6. stops the guest.
#
# It refuses to start while another QEMU guest is running, because a number
# measured next to one says nothing about the bound. ALLOW_BUSY=1 overrides
# that for a development run; host.txt records the count either way.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root"
out=${1:-evidence/final}
media=${BUDGETD_MEDIA:-media/final}
cpus=${QUIET_CPUS:-20 22}
port=${BUDGETD_SSH_PORT:-2302}
guest=$HOME/bin/qnx-guest.sh

"$guest" stop budgetd > /dev/null 2>&1 || true
sleep 2
others=$(pgrep -c qemu-system || true)
if [ "${others:-0}" -gt 0 ] && [ "${ALLOW_BUSY:-0}" != 1 ]; then
    echo "quiet_run: $others other QEMU guest(s) are running; stop them (~/bin/qnx-guest.sh status)" >&2
    echo "quiet_run: or set ALLOW_BUSY=1 for a development run" >&2
    exit 1
fi
echo "quiet_run: host load $(cut -d' ' -f1-3 /proc/loadavg), other guests: ${others:-0}"

# shellcheck disable=SC1091
source "$HOME/qnx800/qnxsdp-env.sh" > /dev/null
make qnx > /dev/null
"$guest" start budgetd "$port"
# shellcheck disable=SC2086
scripts/host/guest.sh pin $cpus
scripts/host/guest.sh deploy > /dev/null
scripts/host/guest.sh run
echo "quiet_run: the run is going; about 75 minutes. Progress: scripts/host/guest.sh ssh cat /tmp/full.log"
scripts/host/guest.sh wait
rm -rf "$out"
BUDGETD_MEDIA=$media scripts/host/guest.sh fetch "$out"
{
    echo "commit: $(git rev-parse HEAD)$(git diff --quiet || echo ' (with uncommitted changes)')"
    echo "vCPU pinning asked for: $cpus"
    echo "other QEMU guests at the start: ${others:-0}"
} >> "$out/host.txt"
if [ -s "$out/run.json" ]; then
    python3 -m host.report "$out" > "$out/report.md" || echo "quiet_run: host.report failed; summary.md is still valid" >&2
fi
"$guest" stop budgetd
echo "quiet_run: done. Results in $out (start with summary.md), charts in $media."
