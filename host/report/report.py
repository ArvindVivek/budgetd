"""Evidence report generator (design 7.6): loop CSVs and event logs to markdown.

A run directory holds run.json plus, for each scenario, a loop CSV and
(optionally) an event log:

    {
      "title": "Scenarios S2 and S4",          optional
      "source": "vm" | "simulator",
      "date": "2026-12-02",                     optional
      "bound_ns": 7200000,                      B for the whole run
      "scenarios": {
        "S2": {"csv": "S2.csv", "events": "S2.events",
               "rule_ns": 7200000,              optional, defaults to B
               "description": "..."}            optional
      }
    }

Every number is shown for all windows (the headline) and again without the
windows flagged as stalled. A window is stalled when its `window` event says
stalled=1, or when a release in it was late by more than B in a window that has
no `exhausted` event (so the budget cannot explain the delay).
"""
import csv
import gzip
import json
from bisect import bisect_left
from pathlib import Path

from host import fmt_ms, pct

VM_LINE = ("All numbers come from a QNX 8.0 guest under QEMU/KVM inside WSL2 on a "
           "Windows 11 PC, measured against our own pre-registered bound; they are "
           "not QNX performance claims.")
SIM_LINE = ("All numbers come from the host simulator, not from a QNX machine. The "
            "VM is the judge; a simulator number is a prediction.")

CSV_COLUMNS = ["seq", "release_ns", "start_ns", "end_ns", "delay_ns", "response_ns", "miss"]


class ReportError(ValueError):
    """The run directory is missing something or has a file we cannot read."""


# --- loading ---------------------------------------------------------------

def parse_event_line(line):
    """{"t": int, "event": str, <field>: str...} or None for a line we skip."""
    fields = {}
    for tok in line.split():
        k, eq, v = tok.partition("=")
        if eq:
            fields[k] = v
    try:
        fields["t"] = int(fields["t"])
    except (KeyError, ValueError):
        return None
    if "event" not in fields:
        return None
    return fields


def load_events(path):
    out = []
    for line in _text(path).splitlines():
        ev = parse_event_line(line)
        if ev:
            out.append(ev)
    return out


def load_loop_csv(path):
    rows = []
    with _open(path) as f:
        rd = csv.reader(f)
        head = next(rd, None)
        if head is None or [h.strip() for h in head] != CSV_COLUMNS:
            raise ReportError("%s: expected the header %s" % (path, ",".join(CSV_COLUMNS)))
        for n, rec in enumerate(rd, 2):
            if not rec:
                continue
            try:
                vals = [int(x) for x in rec]
                if len(vals) != len(CSV_COLUMNS):
                    raise ValueError("wrong number of columns")
            except ValueError as e:
                raise ReportError("%s line %d: %s" % (path, n, e))
            rows.append(dict(zip(CSV_COLUMNS, vals)))
    return rows


# --- stalled windows -------------------------------------------------------

def classify(rows, events, bound_ns):
    """Which releases fall in a stalled window.

    Window i ends at bounds[i] (the t of a `window` event) and starts after the
    previous one; releases after the last window event share one open window.
    Returns (stalled flags per row, details dict).
    """
    bounds = sorted({e["t"] for e in events if e["event"] == "window"})
    by_event = {bisect_left(bounds, e["t"]) for e in events
                if e["event"] == "window" and e.get("stalled") == "1"}
    exhausted = {bisect_left(bounds, e["t"]) for e in events if e["event"] == "exhausted"}
    win = [bisect_left(bounds, r["release_ns"]) for r in rows]
    by_late = {w for r, w in zip(rows, win)
               if r["delay_ns"] > bound_ns and w not in exhausted} - by_event
    stalled = by_event | by_late
    flags = [w in stalled for w in win]
    trailing = 1 if any(w == len(bounds) for w in win) else 0
    return flags, {
        "windows": len(bounds) + trailing,
        "stalled_by_event": len(by_event),
        "stalled_by_late_release": len(by_late),
        "stalled": len(stalled),
        "excluded_releases": sum(flags),
    }


# --- numbers ---------------------------------------------------------------

def summarize(rows):
    return {
        "releases": len(rows),
        "misses": sum(1 for r in rows if r["miss"]),
        "max_delay_ns": max((r["delay_ns"] for r in rows), default=None),
    }


def verdict(stats, rule_ns):
    if stats["releases"] == 0:
        return "no data"
    return "pass" if stats["misses"] == 0 and stats["max_delay_ns"] <= rule_ns else "FAIL"


def _delay_cell(stats, bound_ns):
    d = stats["max_delay_ns"]
    if d is None:
        return "-"
    return "%s, %s of B = %s" % (fmt_ms(d), pct(d, bound_ns), fmt_ms(bound_ns))


def _misses_cell(stats):
    if stats["releases"] == 0:
        return "-"
    return "%d (%s of %d releases)" % (stats["misses"], pct(stats["misses"], stats["releases"]),
                                       stats["releases"])


# --- run directory ---------------------------------------------------------

def load_run(run_dir):
    run_dir = Path(run_dir)
    f = run_dir / "run.json"
    if not f.is_file():
        raise ReportError("%s has no run.json" % run_dir)
    try:
        run = json.loads(f.read_text(encoding="utf-8"))
    except ValueError as e:
        raise ReportError("run.json is not valid JSON: %s" % e)
    if run.get("source") not in ("vm", "simulator"):
        raise ReportError('run.json: "source" must be "vm" or "simulator"')
    if not isinstance(run.get("bound_ns"), int) or run["bound_ns"] <= 0:
        raise ReportError('run.json: "bound_ns" must be a positive whole number of nanoseconds')
    if not run.get("scenarios"):
        raise ReportError('run.json: "scenarios" is empty')
    return run


def _find(path):
    """The file, or the .gz beside it (the guest run packs files over 100 KB)."""
    path = Path(path)
    gz = Path(str(path) + ".gz")
    return path if path.is_file() or not gz.is_file() else gz


def _open(path):
    path = Path(path)
    if path.suffix == ".gz":
        return gzip.open(path, "rt", newline="", encoding="utf-8")
    return open(path, newline="", encoding="utf-8")


def _text(path):
    with _open(path) as f:
        return f.read()


def analyze(run_dir, run):
    """Per scenario: stats for both columns, stall details, verdicts."""
    run_dir = Path(run_dir)
    bound = run["bound_ns"]
    out = []
    for name, sc in run["scenarios"].items():
        csv_path = _find(run_dir / sc["csv"])
        if not csv_path.is_file():
            raise ReportError("scenario %s: %s is missing" % (name, csv_path))
        rows = load_loop_csv(csv_path)
        ev_path = _find(run_dir / sc["events"]) if sc.get("events") else None
        if ev_path is not None and not ev_path.is_file():
            raise ReportError("scenario %s: %s is missing" % (name, ev_path))
        if ev_path is not None:
            flags, detail = classify(rows, load_events(ev_path), bound)
        else:
            flags, detail = [False] * len(rows), None
        rule = int(sc.get("rule_ns", bound))
        kept = [r for r, s in zip(rows, flags) if not s]
        all_s, kept_s = summarize(rows), summarize(kept)
        out.append({"name": name, "description": sc.get("description"), "rule_ns": rule,
                    "all": all_s, "kept": kept_s, "detail": detail,
                    "verdict_all": verdict(all_s, rule), "verdict_kept": verdict(kept_s, rule)})
    return out


def build_report(run_dir):
    run = load_run(run_dir)
    bound = run["bound_ns"]
    scenarios = analyze(run_dir, run)
    total_stalled = sum(s["detail"]["stalled"] for s in scenarios if s["detail"])

    title = run.get("title") or "Budgetd evidence report"
    if total_stalled:
        title += " (this run had stalled windows)"
    lines = ["# " + title, ""]
    lines.append(VM_LINE if run["source"] == "vm" else SIM_LINE)
    lines.append("")
    meta = ["Source: %s." % ("QNX 8.0 VM" if run["source"] == "vm" else "host simulator"),
            "Wakeup bound B: %s (computed before the run)." % fmt_ms(bound)]
    if run.get("date"):
        meta.insert(0, "Date: %s." % run["date"])
    lines += [" ".join(meta), ""]

    lines += ["## Headline (all windows)", "",
              "| Scenario | Misses | Max wakeup delay | Rule | Verdict |",
              "|---|---|---|---|---|"]
    for s in scenarios:
        a = s["all"]
        lines.append("| %s | %s | %s | %s | %s |" % (
            s["name"], _misses_cell(a), _delay_cell(a, bound),
            "%s, %s of B" % (fmt_ms(s["rule_ns"]), pct(s["rule_ns"], bound)), s["verdict_all"]))
    lines.append("")

    for s in scenarios:
        lines.append("## " + s["name"] + (": " + s["description"] if s["description"] else ""))
        lines.append("")
        a, k = s["all"], s["kept"]
        lines += ["| | All windows | Windows not flagged as stalled |", "|---|---|---|",
                  "| Releases | %d | %d |" % (a["releases"], k["releases"]),
                  "| Misses | %s | %s |" % (_misses_cell(a), _misses_cell(k)),
                  "| Max wakeup delay | %s | %s |" % (_delay_cell(a, bound), _delay_cell(k, bound)),
                  "| Verdict against the rule (%s) | %s | %s |" % (
                      fmt_ms(s["rule_ns"]), s["verdict_all"], s["verdict_kept"]),
                  ""]
        d = s["detail"]
        if d is None:
            lines += ["No event log for this scenario, so no window is flagged as stalled "
                      "and both columns are the same.", ""]
        elif d["stalled"]:
            lines += ["Stalled windows: %d of %d (%d flagged by a `window ... stalled=1` event, "
                      "%d by a release late by more than B with no `exhausted` event). "
                      "%d releases are left out of the second column."
                      % (d["stalled"], d["windows"], d["stalled_by_event"],
                         d["stalled_by_late_release"], d["excluded_releases"]), ""]
        else:
            lines += ["Stalled windows: 0 of %d." % d["windows"], ""]

    lines += ["## How to read this", "",
              "- The headline is the all-windows column. Nothing is removed from it.",
              "- The second column leaves out stalled windows, to show how much of a result "
              "is the hypervisor and not the scheduler. It never replaces the headline.",
              "- A window is stalled when its `window` event says `stalled=1`, or when a "
              "release in it was late by more than B in a window with no `exhausted` event.",
              "- The percentage next to a delay is the delay divided by B. A miss is a release "
              "that finished more than one period after its planned time.", ""]
    return "\n".join(lines)


def main(argv=None):
    import argparse
    import sys
    p = argparse.ArgumentParser(
        prog="python3 -m host.report",
        description="Turn a run folder (run.json, loop CSVs, event logs) into a markdown "
                    "evidence report. Each number is shown for all windows and for the "
                    "windows not flagged as stalled.")
    p.add_argument("run_dir", help="folder with run.json and the scenario files")
    p.add_argument("--out", help="write the report here (default: print it)")
    args = p.parse_args(argv)
    try:
        text = build_report(args.run_dir)
    except (ReportError, FileNotFoundError) as e:
        print("error: %s" % e, file=sys.stderr)
        return 2
    if args.out:
        Path(args.out).write_text(text, encoding="utf-8")
        print("Wrote %s" % args.out)
    else:
        print(text)
    return 0
