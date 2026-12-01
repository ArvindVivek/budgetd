#!/usr/bin/env python3
"""fill_results.py - put the numbers of one evidence run into the docs.

    python3 scripts/host/fill_results.py EVIDENCE_DIR [--kind final|development] [--check]

EVIDENCE_DIR is a directory that `python3 -m host.report.qnxrun` has
summarized (evidence/final after scripts/host/quiet_run.sh, or
evidence/dev-2026-11-30b). The script rewrites the text between

    <!-- results:begin -->  ...  <!-- results:end -->

in README.md and docs/submission-form.md, so that every number in those two
files is copied from summary.csv, attacks.csv/model.csv/random.csv and the S8
verdict, not typed. With --check it changes nothing and exits 1 if the files
are not up to date with the evidence. Nothing here judges a result: pass and
fail words come from the run's own verdict.txt.
"""
import argparse
import csv
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BEGIN = "<!-- results:begin -->"
END = "<!-- results:end -->"


def ms(ns, digits=2):
    return ("%." + str(digits) + "f ms") % (int(ns) / 1e6)


def load(ev):
    rows = {}
    with open(ev / "summary.csv", newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            rows[r["run"]] = r
    return rows


def judged(ev, name):
    """(runs, breaches, misses_total) from a redteam csv, or None."""
    p = ev / (name + ".csv")
    if not p.exists():
        return None
    with open(p, newline="", encoding="utf-8") as f:
        rd = list(csv.DictReader(f))
    return len(rd), sum(int(r["breach"]) for r in rd), [r for r in rd if int(r["breach"])]


def s8_line(ev):
    p = ev / "S8" / "verdict.txt"
    return p.read_text(encoding="utf-8", errors="replace").strip() if p.exists() else ""


def table(ev, kind):
    r = load(ev)
    out = []
    add = out.append

    def get(name):
        return r.get(name)

    def word(row):
        v = row["verdict"]
        return v if v else "reported"

    add("| Scenario | Result |")
    add("|----------|--------|")
    s0 = get("S0")
    if s0:
        add("| S0: loop alone (measures J0) | J0 = %s over %s releases; the guest's canary was up to %s late "
            "in the same run |" % (ms(s0["max_delay_ns"]), s0["releases"], ms(s0["canary_max_late_ns"])))
    s1 = get("S1")
    if s1:
        add("| S1: 8-thread hog, no Budgetd | %s of %s releases missed their deadline (expected) |"
            % (s1["misses"], s1["releases"]))
    for name, label in (("S2", "S2: same hog under Budgetd, 2 ms in 10 ms"),
                        ("S2T", "S2T: the same with `budgetd -m timer` (the first registered mechanism)")):
        x = get(name)
        if x:
            add("| %s | %s misses in %s releases, longest start delay %s, p99 %s (%s). Late releases: %s with the "
                "canary late too, %s with budgetd's own events late, %s attributable to the capped group |"
                % (label, x["misses"], x["releases"], ms(x["max_delay_ns"]), ms(x["p99_delay_ns"]),
                   word(x), x["late_with_canary"] or "0", x["late_budgetd_events_late"] or "0",
                   x["late_attributable_to_group"] or "0"))
    for name, label in (("S4", "S4: 50 threads that raise themselves back to priority 40"),
                        ("S5", "S5: 10 forked children"),
                        ("S6", "S6: bursts across window edges"),
                        ("S7", "S7: `-m timer`, the hog holds its own CPU-time timer")):
        x = get(name)
        if x:
            extra = ", %s escapes caught" % x["escapes"] if name == "S4" else ""
            add("| %s | %s misses in %s releases, longest start delay %s (%s)%s |"
                % (label, x["misses"], x["releases"], ms(x["max_delay_ns"]), word(x), extra))
    s8 = s8_line(ev)
    if s8:
        add("| S8: SIGKILL budgetd while a group is lowered, restart | %s |" % s8.replace("|", "/"))
    cpu = [(n, get("S9/%d" % n)) for n in (1, 4, 16)]
    if all(x for _, x in cpu):
        add("| S9: budgetd's own CPU use, 1, 4 and 16 groups | %s of one CPU, with %s, %s and %s misses in the loop beside it |"
            % (", ".join("%s%%" % x["budgetd_cpu_percent"] for _, x in cpu), cpu[0][1]["misses"],
               cpu[1][1]["misses"], cpu[2][1]["misses"]))
    for name, label in (("S11a", "S11 (a): IPC flood, cap the hog only"),
                        ("S11b", "S11 (b): cap the server too"),
                        ("S11c", "S11 (c): plus lowering the senders")):
        x = get(name)
        if x:
            add("| %s | %s of %s releases missed, longest start delay %s (%s) |"
                % (label, x["misses"], x["releases"], ms(x["max_delay_ns"]), word(x)))
    for name, label in (("attacks", "regression programs in `tests/attacks`"),
                        ("model", "the 10 programs the AI model wrote (saved batch of 2026-11-29)"),
                        ("random", "the 10 random programs next to them (the baseline)")):
        j = judged(ev, name)
        if j:
            n, b, bad = j
            names = ", ".join(x["id"] for x in bad)
            add("| S10: %s | %d programs judged, %d against the rule%s |" % (label, n, b,
                (" (" + names + ")") if bad else ""))
    return "\n".join(out)


def paragraph(ev, kind):
    r = load(ev)
    s0, s1, s2 = r.get("S0"), r.get("S1"), r.get("S2")
    c = [r.get("S11" + k) for k in "abc"]
    parts = []
    if s0:
        parts.append("S0 measured J0 = %s." % ms(s0["max_delay_ns"]))
    if s1:
        parts.append("Without Budgetd the hog made the loop miss %s of %s deadlines." % (s1["misses"], s1["releases"]))
    if s2:
        parts.append("With a 2 ms in 10 ms cap, S2 had %s misses in %s releases and a longest start delay of %s; "
                     "%s of the late releases came with the guest's own canary late, %s with Budgetd's own "
                     "events late, %s are attributable to the capped group."
                     % (s2["misses"], s2["releases"], ms(s2["max_delay_ns"]), s2["late_with_canary"] or "0",
                        s2["late_budgetd_events_late"] or "0", s2["late_attributable_to_group"] or "0"))
    if all(c):
        parts.append("In the IPC flood, capping the hog alone missed %s of %s deadlines, capping the server too "
                     "missed %s of %s, and lowering the senders as well missed %s of %s."
                     % (c[0]["misses"], c[0]["releases"], c[1]["misses"], c[1]["releases"], c[2]["misses"],
                        c[2]["releases"]))
    return " ".join(parts)


def rewrite(path, block, check):
    text = path.read_text(encoding="utf-8")
    if BEGIN not in text or END not in text:
        print("fill_results: no markers in %s" % path, file=sys.stderr)
        return False
    i, j = text.index(BEGIN), text.index(END)
    new = text[:i] + BEGIN + "\n" + block + "\n" + text[j:]
    if new == text:
        return True
    if check:
        print("fill_results: %s is not up to date" % path, file=sys.stderr)
        return False
    path.write_text(new, encoding="utf-8")
    return True


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("evidence")
    ap.add_argument("--kind", choices=["final", "development"], default=None)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args(argv)
    ev = Path(a.evidence)
    if not (ev / "summary.csv").exists():
        print("fill_results: run python3 -m host.report.qnxrun %s first" % ev, file=sys.stderr)
        return 2
    kind = a.kind or ("final" if ev.name == "final" else "development")
    where = "`%s/`" % ev.as_posix().replace(str(ROOT) + "/", "")
    if kind == "final":
        head = ("Measured on a QEMU/KVM guest on an otherwise idle PC; every number is in %s (start with "
                "`summary.md`)." % where)
    else:
        head = ("**Development numbers**: measured while other work was running on the same PC, so the guest's "
                "own clock was late at times (the canary column of `summary.md` says when). Every number is in "
                "%s. The final run on a quiet machine goes to `evidence/final/` and replaces these." % where)
    ok = rewrite(ROOT / "README.md", head + "\n\n" + table(ev, kind), a.check)
    ok = rewrite(ROOT / "docs" / "submission-form.md", head + "\n\n" + paragraph(ev, kind), a.check) and ok
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
