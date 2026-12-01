"""Summarize a directory of QNX guest runs: loop results next to the canary.

    python3 -m host.report.qnxrun EVIDENCE_DIR [--media MEDIA_DIR]

EVIDENCE_DIR is /tmp/evidence copied from the guest: one directory per
scenario (S0, S2, S11c, S9/4, redteam/<id>, ...), each with loop.csv and
canary.csv and, when budgetd ran, events.log, bound.txt and verdict.txt
(scripts/qnx/run_scenario.sh, redteam_judge.sh).

Writes into EVIDENCE_DIR:
    summary.csv   one row per run, every number below
    summary.md    the same as a table, with the rule each run was judged by
    run.json      input for `python3 -m host.report EVIDENCE_DIR`

With --media, also writes one chart file per run into MEDIA_DIR:
    <run>-per-second.csv   second, releases, misses, max_delay_ns,
                           p99_delay_ns, canary_max_late_ns

Why the canary columns: the guest is a QEMU/KVM machine inside WSL2, so the
host can stop a virtual CPU and no guest program can see it directly. The
canary (target/tools/canary.c) is a FIFO 63 thread on the loop's CPU that no
capped thread can delay; when it wakes late, the machine was late. For every
run we therefore report

    canary_max_late_ns        the worst the machine did in that run
    late_with_canary          loop releases later than the rule in a 10 ms
                              bucket (or the one before) where the canary
                              was late by more than half a tick
    late_without_canary       the same, where the canary was on time: these
                              are budgetd's, with no excuse

The verdict never uses the canary: a run passes or fails on the loop alone.
"""
import argparse
import bisect
import csv
import gzip
import json
import re
import sys
from pathlib import Path

BUCKET_NS = 10_000_000
S9_SECONDS = 50.0             # the two `pidin times` snapshots of S9 are 50 s apart
CANARY_LATE_NS = 500_000      # half a 1 ms tick
# A window event is "late" for budgetd when it is later than one tick plus the
# reaction cap (the stall detector of design 5.4). A window edge is served at
# a tick, so it is up to one tick late on a healthy machine, and on some boots
# a whole tick late every time (design 5.3.2): that is not a stall.
BUDGETD_LATE_US = 1500
# Registered overshoot at exhaustion: one tick of polling plus the reaction cap
# (design 5.3). Above it, the guest's CPU 0 must have been late (design 5.3.2).
OVERSHOOT_LIMIT_US = 1500
LOOP_COLUMNS = ["seq", "release_ns", "start_ns", "end_ns", "delay_ns", "response_ns", "miss"]


def open_text(path):
    """The file, or the .gz beside it (evidence files over 1 MB are committed gzipped)."""
    path = Path(path)
    if not path.exists() and Path(str(path) + ".gz").exists():
        return gzip.open(str(path) + ".gz", "rt", newline="", encoding="utf-8", errors="replace")
    return open(path, newline="", encoding="utf-8", errors="replace")


def exists_any(path):
    return Path(path).exists() or Path(str(path) + ".gz").exists()


def read_loop(path):
    rows = []
    with open_text(path) as f:
        rd = csv.reader(f)
        head = next(rd, None)
        if head != LOOP_COLUMNS:
            raise ValueError("%s: unexpected header" % path)
        for rec in rd:
            if len(rec) == len(LOOP_COLUMNS):
                rows.append([int(x) for x in rec])
    return rows


def read_canary(path):
    """{bucket_start_ns: (wakes, max_late_ns, skipped_ticks)}"""
    out = {}
    if not exists_any(path):
        return out
    with open_text(path) as f:
        rd = csv.reader(f)
        next(rd, None)
        for rec in rd:
            if len(rec) == 4:
                out[int(rec[0])] = (int(rec[1]), int(rec[2]), int(rec[3]))
    return out


def percentile(sorted_vals, p):
    if not sorted_vals:
        return 0
    k = min(len(sorted_vals) - 1, int(round(p * (len(sorted_vals) - 1))))
    return sorted_vals[k]


def canary_late_near(canary, release_ns):
    """Was the canary late in the release's bucket, the one before or after?
    A bucket with no wake at all was slept through: that is late too."""
    b = release_ns // BUCKET_NS * BUCKET_NS
    for k in (b - BUCKET_NS, b, b + BUCKET_NS):
        row = canary.get(k)
        if row is None:
            continue
        if row[0] == 0 or row[1] > CANARY_LATE_NS or row[2] > 0:
            return True
    return False


def window_events(run_dir):
    """[(t_ns, late_us, stalled)] for every window event of budgetd."""
    p = run_dir / "events.log"
    out = []
    if not exists_any(p):
        return out
    with open_text(p) as f:
        for line in f:
            m = re.match(r"t=(\d+) .* event=window .*stalled=(\d) late_us=(-?\d+)", line)
            if not m:
                m2 = re.match(r"t=(\d+) .* event=window .*late_us=(-?\d+).*stalled=(\d)", line)
                if not m2:
                    continue
                out.append((int(m2.group(1)), int(m2.group(2)), int(m2.group(3))))
            else:
                out.append((int(m.group(1)), int(m.group(3)), int(m.group(2))))
    return out


def budgetd_late_near(wins, times, release_ns, end_ns):
    """Were budgetd's own window events late (more than half a tick, or marked
    stalled) between 30 ms before the release and 30 ms after the job ended,
    or was there a gap of more than 25 ms between two of them there? Then
    budgetd itself was not running, and that is not the capped group's doing."""
    lo = bisect.bisect_left(times, release_ns - 30_000_000)
    hi = bisect.bisect_right(times, end_ns + 30_000_000)
    for k in range(lo, hi):
        if wins[k][1] > BUDGETD_LATE_US or wins[k][2]:
            return True
    for k in range(max(lo - 1, 0), min(hi, len(times) - 1)):
        if times[k + 1] - times[k] > 25_000_000:
            return True
    return False


def budgetd_cpu(run_dir):
    """(seconds, share of one CPU) of budgetd between the two `pidin times`
    snapshots of scenario S9, or None."""
    vals = []
    for n in ("budgetd_times_start.txt", "budgetd_times_end.txt"):
        f = run_dir / n
        if not f.exists():
            return None
        m = re.findall(r"\s(\d+\.\d+)\s+\d+\.\d+\s+\d+\.\d+\s+\d+\.\d+\s*$",
                       f.read_text(encoding="utf-8", errors="replace"), re.M)
        if not m:
            return None
        vals.append(float(m[-1]))
    secs = vals[1] - vals[0]
    return secs, secs / S9_SECONDS


def rule_of(run_dir):
    """(rule_ns or None, verdict word) from verdict.txt, or, for a red-team
    program, from its row of <queue>.csv (redteam_judge.sh) one folder up."""
    v = run_dir / "verdict.txt"
    if not v.exists():
        sheet = run_dir.parent.with_name(run_dir.parent.name + ".csv")
        if sheet.exists():
            with open(sheet, newline="", encoding="utf-8") as f:
                for row in csv.DictReader(f):
                    if row.get("id") == run_dir.name:
                        return int(row["rule_ns"]), ("FAIL" if row["breach"] == "1" else "PASS")
        return None, ""
    text = v.read_text(encoding="utf-8", errors="replace")
    m = re.search(r"\(rule (\d+) ns\): (PASS|FAIL)", text)
    if m:
        return int(m.group(1)), m.group(2)
    return None, "reported"


def event_counts(run_dir):
    p = run_dir / "events.log"
    out = {"exhausted": 0, "breach": 0, "escape": 0, "stalled": 0, "max_reaction_us": 0,
           "max_overshoot_us": 0, "window": 0}
    if not exists_any(p):
        return out
    with open_text(p) as f:
        lines = f.read().splitlines()
    for line in lines:
        m = re.search(r" event=(\w+)", line)
        if not m:
            continue
        ev = m.group(1)
        if ev in out:
            out[ev] += 1
        if ev == "window" and " stalled=1" in line:
            out["stalled"] += 1
        if ev == "exhausted":
            r = re.search(r"reaction_us=(\d+)", line)
            o = re.search(r"overshoot_us=(-?\d+)", line)
            if r:
                out["max_reaction_us"] = max(out["max_reaction_us"], int(r.group(1)))
            if o:
                out["max_overshoot_us"] = max(out["max_overshoot_us"], int(o.group(1)))
    return out


def exhaust_events(run_dir):
    """[(t_ns, overshoot_us, poll_late_us, reaction_us)] of every exhausted event."""
    p = run_dir / "events.log"
    out = []
    if not exists_any(p):
        return out
    with open_text(p) as f:
        for line in f:
            if " event=exhausted " not in line:
                continue
            t = re.match(r"t=(\d+)", line)
            o = re.search(r"overshoot_us=(-?\d+)", line)
            if not (t and o):
                continue
            pl = re.search(r"poll_late_us=(\d+)", line)
            rc = re.search(r"reaction_us=(\d+)", line)
            out.append((int(t.group(1)), int(o.group(1)), int(pl.group(1)) if pl else 0,
                        int(rc.group(1)) if rc else 0))
    return out


def overshoot_summary(run_dir):
    """Overshoot at exhaustion, and what explains the windows above the registered
    limit: a second canary on budgetd's CPU (canary0.csv) that was late, by at
    least the excess, in the interval from the tick the poll was asked for to the
    end of the lowering. Returns None when the run has no exhausted event."""
    ex = exhaust_events(run_dir)
    if not ex:
        return None
    vals = sorted(e[1] for e in ex)
    over = [e for e in ex if e[1] > OVERSHOOT_LIMIT_US]
    c0 = read_canary(run_dir / "canary0.csv")
    res = {
        "n": len(ex),
        "median_us": percentile(vals, 0.50),
        "p99_us": percentile(vals, 0.99),
        "max_us": vals[-1],
        "over": len(over),
        "unexplained": "",
        "canary0_max_late_ns": "",
    }
    if c0:
        starts = sorted(c0)
        res["canary0_max_late_ns"] = max(v[1] for v in c0.values())
        unexplained = 0
        for t, ov, pl, rc in over:
            lo = bisect.bisect_left(starts, t - (pl + rc) * 1000 - 1_500_000)
            hi = bisect.bisect_right(starts, t)
            late = max((c0[k][1] for k in starts[lo:hi]), default=0)
            if late < (ov - OVERSHOOT_LIMIT_US) * 1000:
                unexplained += 1
        res["unexplained"] = unexplained
    return res


def summarize(run_dir, name):
    rows = read_loop(run_dir / "loop.csv")
    canary = read_canary(run_dir / "canary.csv")
    rule, word = rule_of(run_dir)
    delays = sorted(r[4] for r in rows)
    lates = [r[4] for r in rows]
    c_lates = sorted(v[1] for v in canary.values() if v[0] > 0)
    limit = rule if rule is not None else None
    wins = window_events(run_dir)
    wtimes = [w[0] for w in wins]
    with_c = without_c = budgetd_only = 0
    quiet_max = 0
    for r in rows:
        near = canary_late_near(canary, r[1]) if canary else False
        if not near and r[4] > quiet_max:
            quiet_max = r[4]
        if limit is not None and (r[4] > limit or r[6]):
            if near:
                with_c += 1
            else:
                without_c += 1
                if wins and budgetd_late_near(wins, wtimes, r[1], r[3]):
                    budgetd_only += 1
    cpu = budgetd_cpu(run_dir)
    ev = event_counts(run_dir)
    osum = overshoot_summary(run_dir)
    return {
        "run": name,
        "releases": len(rows),
        "misses": sum(1 for r in rows if r[6]),
        "max_delay_ns": max(lates) if lates else 0,
        "p50_delay_ns": percentile(delays, 0.50),
        "p99_delay_ns": percentile(delays, 0.99),
        "p999_delay_ns": percentile(delays, 0.999),
        "max_response_ns": max((r[5] for r in rows), default=0),
        "rule_ns": rule if rule is not None else "",
        "verdict": word,
        "max_delay_canary_on_time_ns": quiet_max if canary else "",
        "late_with_canary": with_c if limit is not None and canary else "",
        "late_without_canary": without_c if limit is not None and canary else "",
        "late_budgetd_events_late": budgetd_only if limit is not None and canary else "",
        "late_attributable_to_group": (without_c - budgetd_only) if limit is not None and canary else "",
        "budgetd_cpu_s": "%.3f" % cpu[0] if cpu else "",
        "budgetd_cpu_percent": "%.2f" % (100 * cpu[1]) if cpu else "",
        "canary_wakes": sum(v[0] for v in canary.values()),
        "canary_max_late_ns": max(c_lates) if c_lates else "",
        "canary_p99_late_ns": percentile(c_lates, 0.99) if c_lates else "",
        "canary_buckets_late": sum(1 for v in canary.values()
                                   if v[0] == 0 or v[1] > CANARY_LATE_NS or v[2] > 0),
        "canary_skipped_ticks": sum(v[2] for v in canary.values()),
        "windows": ev["window"],
        "exhausted": ev["exhausted"],
        "escapes": ev["escape"],
        "breach_events": ev["breach"],
        "stalled_windows": ev["stalled"],
        "max_reaction_us": ev["max_reaction_us"],
        "max_overshoot_us": ev["max_overshoot_us"],
        "overshoot_median_us": osum["median_us"] if osum else "",
        "overshoot_p99_us": osum["p99_us"] if osum else "",
        "overshoot_over_limit": osum["over"] if osum else "",
        "overshoot_unexplained": osum["unexplained"] if osum else "",
        "canary0_max_late_ns": osum["canary0_max_late_ns"] if osum else "",
    }, rows, canary


def write_media(media_dir, name, rows, canary):
    if not rows:
        return
    t0 = rows[0][1]
    per = {}
    for r in rows:
        s = (r[1] - t0) // 1_000_000_000
        d = per.setdefault(s, {"n": 0, "m": 0, "delays": [], "c": 0})
        d["n"] += 1
        d["m"] += 1 if r[6] else 0
        d["delays"].append(r[4])
    for start, v in canary.items():
        s = (start - t0) // 1_000_000_000
        if s in per and v[1] > per[s]["c"]:
            per[s]["c"] = v[1]
    path = media_dir / ("%s-per-second.csv" % name.replace("/", "-"))
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["second", "releases", "misses", "max_delay_ns", "p99_delay_ns",
                    "canary_max_late_ns"])
        for s in sorted(per):
            d = per[s]
            ds = sorted(d["delays"])
            w.writerow([s, d["n"], d["m"], ds[-1], percentile(ds, 0.99), d["c"]])


def ms(v):
    return "" if v == "" else "%.3f" % (int(v) / 1e6)


def main(argv=None):
    ap = argparse.ArgumentParser(prog="python3 -m host.report.qnxrun")
    ap.add_argument("evidence")
    ap.add_argument("--media")
    args = ap.parse_args(argv)
    root = Path(args.evidence)
    if not root.is_dir():
        print("qnxrun: no directory %s" % root, file=sys.stderr)
        return 2
    media = Path(args.media) if args.media else None
    if media:
        media.mkdir(parents=True, exist_ok=True)
    out = []
    scen = {}
    loops = sorted(set(p.parent for p in root.rglob("loop.csv")) |
                   set(p.parent for p in root.rglob("loop.csv.gz")))
    for d in loops:
        name = d.relative_to(root).as_posix()
        try:
            row, rows, canary = summarize(d, name)
        except (ValueError, OSError) as e:
            print("qnxrun: skipped %s: %s" % (name, e), file=sys.stderr)
            continue
        out.append(row)
        if media and not name.startswith("redteam"):
            write_media(media, name, rows, canary)
        entry = {"csv": "%s/loop.csv" % name}
        if exists_any(d / "events.log"):
            entry["events"] = "%s/events.log" % name
        if row["rule_ns"] != "":
            entry["rule_ns"] = row["rule_ns"]
        scen[name] = entry
    if not out:
        print("qnxrun: no loop.csv under %s" % root, file=sys.stderr)
        return 1
    cols = list(out[0].keys())
    with open(root / "summary.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        w.writerows(out)
    lines = [
        "| Run | Releases | Misses | Longest start delay (ms) | p99 (ms) | Rule (ms) | Verdict "
        "| Canary worst (ms) | Late, canary late too | Late, canary on time, budgetd's own events late "
        "| Late, attributable to the capped group | budgetd CPU (% of one CPU) |",
        "|---|---|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for r in out:
        lines.append("| %s | %d | %d | %s | %s | %s | %s | %s | %s | %s | %s | %s |" % (
            r["run"], r["releases"], r["misses"], ms(r["max_delay_ns"]), ms(r["p99_delay_ns"]),
            ms(r["rule_ns"]), r["verdict"], ms(r["canary_max_late_ns"]),
            r["late_with_canary"], r["late_budgetd_events_late"],
            r["late_attributable_to_group"], r["budgetd_cpu_percent"]))
    # Overshoot at exhaustion: how far past its budget a group got before budgetd
    # lowered it, per run, with the windows above the registered limit.
    over_rows = [r for r in out if r["overshoot_median_us"] != ""]
    if over_rows:
        lines.append("")
        lines.append("Overshoot at exhaustion, from budgetd's `exhausted` events "
                     "(registered: %.1f ms, one tick of polling plus the reaction cap; "
                     "above it, the CPU-0 canary must have been late by at least the excess):"
                     % (OVERSHOOT_LIMIT_US / 1000))
        lines.append("")
        lines.append("| Run | Exhaustions | Median (ms) | p99 (ms) | Max (ms) | Over the limit "
                     "| Of those, no late CPU-0 canary | CPU-0 canary worst (ms) |")
        lines.append("|---|---|---|---|---|---|---|---|")
        for r in over_rows:
            lines.append("| %s | %d | %.3f | %.3f | %.3f | %d | %s | %s |" % (
                r["run"], r["exhausted"], r["overshoot_median_us"] / 1000,
                r["overshoot_p99_us"] / 1000, r["max_overshoot_us"] / 1000,
                r["overshoot_over_limit"],
                r["overshoot_unexplained"] if r["overshoot_unexplained"] != "" else "not measured",
                ms(r["canary0_max_late_ns"]) if r["canary0_max_late_ns"] != "" else ""))
    # Runs judged by something other than a loop (S8: the journal).
    for v in sorted(root.rglob("verdict.txt")):
        if not (v.parent / "loop.csv").exists():
            lines.append("")
            lines.append(v.read_text(encoding="utf-8", errors="replace").strip())
    (root / "summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    j0 = root / "S0" / "j0_ns"
    run = {"source": "vm", "scenarios": scen}
    if j0.exists():
        run["bound_ns"] = int(j0.read_text().strip()) + 7_000_000
        (root / "run.json").write_text(json.dumps(run, indent=2) + "\n", encoding="utf-8")
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
