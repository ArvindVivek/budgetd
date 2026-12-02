#!/bin/bash
# guest.sh - host side (WSL Ubuntu) of a run on the QNX guest.
#
#   scripts/host/guest.sh deploy          copy build/qnx, scripts and attack programs to the guest
#   scripts/host/guest.sh pin [A B]       pin the guest's two vCPU threads to host CPUs A and B
#   scripts/host/guest.sh calibrate      5 s of the canary: does the guest's clock tick run at 1000 Hz?
#   scripts/host/guest.sh run             start scripts/qnx/full_run.sh on the guest, detached
#   scripts/host/guest.sh wait            block until the run prints FULL_DONE
#   scripts/host/guest.sh fetch DIR       copy /tmp/evidence from the guest to DIR and summarize it
#   scripts/host/guest.sh ssh [CMD...]    a shell or one command on the guest
#
# The guest is the QEMU/KVM machine that ~/bin/qnx-guest.sh starts
# (docs/windows-runbook.md): ssh on 127.0.0.1, port BUDGETD_SSH_PORT
# (default 2302), key ~/.ssh/id_ed25519.
set -u
port=${BUDGETD_SSH_PORT:-2302}
vm=${BUDGETD_VM_DIR:-$HOME/qnx-vm/budgetd}
O=(-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -i "$HOME/.ssh/id_ed25519")
g() { ssh "${O[@]}" -p "$port" root@127.0.0.1 "$@"; }
cp_to() { scp "${O[@]}" -q -P "$port" -r "$1" "root@127.0.0.1:$2"; }
root=$(cd "$(dirname "$0")/../.." && pwd)
cd "$root" || exit 1

case ${1:-} in
deploy)
    [ -x build/qnx/budgetd ] || { echo "guest.sh: run make qnx first" >&2; exit 1; }
    g 'rm -rf /tmp/budgetd; mkdir -p /tmp/budgetd' || exit 1
    free=$(g 'sync; df -k /data | tail -1' | awk '{print $4}')
    [ "${free:-0}" -ge 20000 ] || { echo "guest.sh: only ${free:-?} KB free on the guest's /data (a core file in /data/var/dumper? old evidence?); free it first" >&2; exit 1; }
    cp_to build/qnx /tmp/budgetd/bin
    cp_to scripts/qnx /tmp/budgetd/scripts
    cp_to tests/attacks /tmp/budgetd/attacks
    cp_to tests/fixtures/live/2026-11-29/model /tmp/budgetd/model
    cp_to tests/fixtures/live/2026-11-29/random /tmp/budgetd/random
    # io-sock deadlocks on two vCPUs with its default per_cpu_timers=1
    # (design 5.3.4 item 5); the setting is lost at every boot.
    g 'sysctl net.inet.tcp.per_cpu_timers=0 > /dev/null; ls /tmp/budgetd'
    ;;
pin)
    # The two QEMU threads with the most CPU time are the vCPUs.
    pid=$(cat "$vm/output/qemu.pid") || exit 1
    set -- "${2:-20}" "${3:-22}"
    for tid in $(for t in /proc/"$pid"/task/*; do
            echo "$(awk '{print $14+$15}' "$t/stat") ${t##*/}"
        done | sort -rn | head -2 | awk '{print $2}'); do
        taskset -pc "$1" "$tid"
        shift
    done
    ;;
run)
    g "rm -rf /tmp/evidence; (${GUEST_ENV:-} nohup sh /tmp/budgetd/scripts/full_run.sh > /tmp/full.log 2>&1 &); sleep 1; echo started"
    ;;
wait)
    until g 'grep -q FULL_DONE /tmp/full.log' 2> /dev/null; do sleep 30; done
    g 'cat /tmp/full.log'
    ;;
fetch)
    dir=${2:?usage: guest.sh fetch DIR}
    mkdir -p "$dir" || exit 1
    g 'cp /tmp/full.log /tmp/evidence/full.log; cd /tmp && tar cf - evidence' | tar xf - -C "$dir" --strip-components=1
    {
        echo "host: $(uname -srm), $(nproc) CPUs, load $(cut -d' ' -f1-3 /proc/loadavg)"
        qemu-system-x86_64 --version | head -1
        echo "other qemu guests running on this host: $(($("$HOME/bin/qnx-guest.sh" status | grep -c ": running") - 1))"
        echo "core files on the guest: $(g 'ls /data/var/dumper 2> /dev/null | wc -l')"
        [ -f "$dir/iosock.txt" ] && cat "$dir/iosock.txt"
        pid=$(cat "$vm/output/qemu.pid" 2> /dev/null) && for t in /proc/"$pid"/task/*; do
            echo "qemu thread ${t##*/}: cpus $(taskset -pc "${t##*/}" | sed 's/.*: //'), cpu ticks $(awk '{print $14+$15}' "$t/stat")"
        done
    } > "$dir/host.txt" 2>&1
    python3 -m host.report.qnxrun "$dir" --media "${BUDGETD_MEDIA:-$dir/media}"
    ;;
calibrate)
    # The canary wakes once per tick. A guest whose virtual CPU is shared on
    # the host (two threads on one host CPU, pinned or not) ticks late and
    # skips ticks; the wake count in 5 s says how much of the time the
    # vCPU ran. 5000 is a perfect score.
    g 'mkdir -p /tmp/cal; /tmp/budgetd/bin/canary -s 5 -o /tmp/cal/canary.csv > /dev/null 2>&1; awk -F, "NR>1{n+=\$2; s+=\$4; if(\$3>d)d=\$3} END{print n, d, s}" /tmp/cal/canary.csv'
    ;;
ssh)
    shift
    g "$@"
    ;;
*)
    sed -n 2,9p "$0" >&2
    exit 2
    ;;
esac
