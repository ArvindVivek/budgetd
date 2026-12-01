# pack.sh - keeps a long run inside the guest disk; sourced by lib.sh and full_run.sh.

# pack_tree DIR: gzip every file over 100 KB under DIR. The guest's /data is
# 64 MB and a 10-minute run writes 25 MB of events, so a long run only fits
# if each scenario is packed when it ends. host/report/qnxrun.py reads the
# .gz files as they are.
pack_tree() {
    find "$1" -type f ! -name '*.gz' 2> /dev/null | while read -r f; do
        [ "$(wc -c < "$f")" -gt 100000 ] && gzip -f "$f"
    done
    # qnx6 gives deleted blocks back only at a sync.
    sync
    return 0
}

# need_space KB: stop early, with a clear message, instead of writing a run
# that the disk cannot hold.
need_space() {
    free=$(df -k "$ev_root" 2> /dev/null | awk 'NR > 1 {print $4; exit}')
    [ -z "$free" ] || [ "$free" -ge "$1" ] || die "only $free KB free under $ev_root, need $1 (rm -rf old evidence)"
}
