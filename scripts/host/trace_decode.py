#!/usr/bin/env python3
"""trace_decode.py - read `traceprinter` output of a budgetd trace run.

    traceprinter -f trace.kev > trace.txt
    python3 scripts/host/trace_decode.py trace.txt [--window MS] [--names pid=name,...]

The trace is stopped by probes/p12_traceloop.c at the first release that starts
late; the user event "LATE rel K delay_us D" marks that instant. The report
lists, for the window from MS before the loop's release until it started:

  * who ran on each CPU (THRUNNING events merged into runs) with the thread's
    pid, tid and current priority;
  * every SchedSet (SCHED_SET) aimed at a thread of the focus processes, with
    its caller;
  * thread state changes and message send/receive/reply of the focus processes.

Process names come from the PROCCREATE_NAME events; --names adds or overrides.
"""
import argparse
import re
import sys

FOCUS = {"srv", "hog", "p12_traceloop", "budgetd", "loop", "budget"}


def parse(path):
    ev = []
    cur = None
    names = {}
    pending = None
    cyc = None
    with open(path, errors="replace") as f:
        for line in f:
            m = re.match(r"TRACE_CYCLES_PER_SEC::\s*(\d+)", line.strip())
            if m:
                cyc = int(m.group(1)) / 1e6
            m = re.match(r"t:0x([0-9a-f]+) CPU:(\d+) (\w+)\s*:(\S+)\s*(.*)", line)
            if m:
                cur = {"t": int(m.group(1), 16), "cpu": int(m.group(2)), "cls": m.group(3),
                       "ev": m.group(4), "rest": m.group(5).strip(), "kv": {}}
                ev.append(cur)
                for k, v in re.findall(r"(\w+):(-?\w+)", cur["rest"]):
                    cur["kv"][k] = v
                continue
            m = re.match(r"\s+([\w()\[\]>.-]+):(.*)", line)
            if m and cur is not None:
                cur["kv"].setdefault(m.group(1), m.group(2).strip())
                if cur["ev"] == "PROCCREATE_NAME":
                    if m.group(1) == "pid":
                        pending = int(m.group(2))
                    elif m.group(1) == "name" and pending:
                        names[pending] = m.group(2).strip().split("/")[-1]
    return ev, names, cyc


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("trace")
    ap.add_argument("--window", type=float, default=1.0,
                    help="ms before the late release to include (default 1)")
    ap.add_argument("--names", default="", help="pid=name,... extra names")
    ap.add_argument("--mark", default="LATE",
                    help="text of the user event that ends the window (default LATE: the loop's)")
    ap.add_argument("--min-run", type=float, default=100.0,
                    help="hide runs shorter than this many us unless a focus thread ran")
    ap.add_argument("--budgetd-min", type=float, default=30.0,
                    help="hide runs of budgetd shorter than this many us (default 30; 0 shows every poll)")
    a = ap.parse_args()
    ev, names, cyc = parse(a.trace)
    for kv in filter(None, a.names.split(",")):
        k, v = kv.split("=")
        names[int(k)] = v
    ev = [e for e in ev if e["t"] != 0xFFFFFFFFFFFFFFFF]
    ev.sort(key=lambda e: e["t"])
    late = [e for e in ev if e["cls"] == "USREVENT" and a.mark in e["rest"]]
    if not late:
        sys.exit("no %s user event in the trace" % a.mark)
    le = late[-1]
    m = re.search(r"delay_us (\d+)", le["rest"])
    delay = int(m.group(1)) if m else 0
    print("user event:", le["rest"][:120])
    t_stop = le["t"]
    t_rel = t_stop - int(delay * cyc)
    t_from = t_rel - int(a.window * 1000 * cyc)
    t_to = t_stop + int(200 * cyc)
    focus = {p for p, n in names.items() if n in FOCUS}

    def us(t):
        return (t - t_rel) / cyc

    def nm(pid):
        return names.get(pid, "?")

    print(f"stop event {us(t_stop):.0f} us after the release (delay {delay} us); times are us after the release")
    print("focus: " + ", ".join(f"{names[p]}={p}" for p in sorted(focus)))

    hist = {}
    where = {}
    for e in ev:
        if e["ev"] == "THRUNNING":
            hist.setdefault(e["cpu"], []).append(
                (e["t"], int(e["kv"]["pid"]), int(e["kv"]["tid"]), e["kv"]["priority"]))
            if t_from <= e["t"] <= t_to:
                where.setdefault(names.get(int(e["kv"]["pid"]), "?"), set()).add(e["cpu"])
    print("CPUs each focus process ran on in the window below (the runmasks): " +
          ", ".join("%s on CPU %s" % (n, "+".join(str(c) for c in sorted(where.get(n, ())))
                                      or "-")
                    for n in sorted({names[p] for p in focus})))
    print("\n== who ran, per CPU (same thread merged; short non-focus runs hidden) ==")
    for c in sorted(hist):
        print(f"CPU {c}:")
        merged = []
        for i, (t, pid, tid, pr) in enumerate(hist[c]):
            end = hist[c][i + 1][0] if i + 1 < len(hist[c]) else t_stop
            if end < t_from or t > t_to:
                continue
            key = (pid, tid, pr)
            if merged and merged[-1][0] == key:
                merged[-1][2] = end
            else:
                merged.append([key, max(t, t_from), end])
        for (pid, tid, pr), x, y in merged:
            if (pid in focus and (nm(pid) != "budgetd" or (y - x) / cyc >= a.budgetd_min)) or (y - x) / cyc >= a.min_run:
                print(f"  {us(x):9.0f} .. {us(y):9.0f}  ({(y - x) / cyc:8.0f} us)  {nm(pid)}[{pid}:{tid}] prio {pr}")

    print("\n== SchedSet calls, thread states, messages of the focus processes ==")
    run = {}
    for e in ev:
        if e["ev"] == "THRUNNING":
            run[e["cpu"]] = (int(e["kv"]["pid"]), int(e["kv"]["tid"]))
        if e["t"] < t_from or e["t"] > t_to:
            continue
        who = run.get(e["cpu"], (0, 0))
        kv = e["kv"]
        if e["ev"] == "SCHED_SET/89" and e["cls"] == "KER_CALL":
            tp = int(kv.get("pid", 0))
            if tp in focus:
                print(f"{us(e['t']):9.0f} CPU{e['cpu']} SchedSet by {nm(who[0])}[{who[0]}:{who[1]}] -> "
                      f"{nm(tp)}[{tp}:{kv.get('tid')}] policy {kv.get('policy')} prio {kv.get('sched_priority')}")
        elif e["cls"] == "THREAD" and e["ev"] != "THRUNNING":
            pid = int(kv["pid"])
            if pid in focus and nm(pid) != "budgetd":
                print(f"{us(e['t']):9.0f} CPU{e['cpu']} {e['ev']:10s} {nm(pid)}[{pid}:{kv.get('tid', '-')}] prio {kv.get('priority', '-')}")
        elif e["cls"] == "COMM" and e["ev"] in ("SND_MESSAGE", "REC_MESSAGE", "REPLY_MESSAGE"):
            other = int(kv.get("pid", 0))
            if (who[0] in focus or other in focus) and nm(who[0]) != "budgetd" and nm(other) != "budgetd":
                print(f"{us(e['t']):9.0f} CPU{e['cpu']} {e['ev']:13s} by {nm(who[0])}[{who[0]}:{who[1]}] peer {nm(other)}[{other}]")


if __name__ == "__main__":
    main()
