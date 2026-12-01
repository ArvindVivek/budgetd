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
import csv
import json
import re
import sys
from pathlib import Path

BUCKET_NS = 10_000_000
CANARY_LATE_NS = 500_000      # half a 1 ms tick
LOOP_COLUMNS = ["seq", "release_ns", "start_ns", "end_ns", "delay_ns", "response_ns", "miss"]


def read_loop(path):
    rows = []
    with open(path, newline="", encoding="utf-8") as f:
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
    if not path.exists():
        return out
    with open(path, newline="", encoding="utf-8") as f:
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


def rule_of(run_dir):
    """(rule_ns or None, verdict word) from verdict.txt."""
    v = run_dir / "verdict.txt"
    if not v.exists():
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
    if not p.exists():
        return out
    for line in p.read_text(encoding="utf-8", errors="replace").splitlines():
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


def summarize(run_dir, name):
    rows = read_loop(run_dir / "loop.csv")
    canary = read_canary(run_dir / "canary.csv")
    rule, word = rule_of(run_dir)
    delays = sorted(r[4] for r in rows)
    lates = [r[4] for r in rows]
    c_lates = sorted(v[1] for v in canary.values() if v[0] > 0)
    limit = rule if rule is not None else None
    with_c = without_c = 0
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
    ev = event_counts(run_dir)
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
    for loop in sorted(root.rglob("loop.csv")):
        d = loop.parent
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
        if (d / "events.log").exists():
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
        "| Canary worst (ms) | Late, canary late too | Late, canary on time |",
        "|---|---|---|---|---|---|---|---|---|---|",
    ]
    for r in out:
        lines.append("| %s | %d | %d | %s | %s | %s | %s | %s | %s | %s |" % (
            r["run"], r["releases"], r["misses"], ms(r["max_delay_ns"]), ms(r["p99_delay_ns"]),
            ms(r["rule_ns"]), r["verdict"], ms(r["canary_max_late_ns"]),
            r["late_with_canary"], r["late_without_canary"]))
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
