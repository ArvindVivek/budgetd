"""Save confirmed VM breaks as regression programs (design section 12, step 5).

Reads the VM judge's redteam.csv (header
id,file,releases,misses,max_delay_ns,rule_ns,breach). Each row with breach set
is saved as the next tests/attacks/NNN-<name>.hog with a comment header saying
what it found, when, where it came from, and "fixed by: pending". From then on
the simulator runs it on every `make test`.
"""
import datetime
import json
import re
from pathlib import Path

from host import fmt_ms, pct
from host.redteam import REPO, slug
from host.redteam.compare import is_true, read_vm_csv

ATTACKS_DIR = REPO / "tests" / "attacks"

_NUMBERED = re.compile(r"^(\d+)-")
_ID_PREFIX = re.compile(r"^[mr]\d+-")


class IngestError(RuntimeError):
    pass


def next_number(attacks_dir):
    top = 0
    d = Path(attacks_dir)
    if d.is_dir():
        for f in d.glob("*.hog"):
            m = _NUMBERED.match(f.name)
            if m:
                top = max(top, int(m.group(1)))
    return top + 1


def normalized_body(text):
    """The program without comments and spacing, to spot a program saved twice."""
    lines = []
    for ln in text.splitlines():
        ln = ln.split("#", 1)[0].strip()
        if ln:
            lines.append(" ".join(ln.split()))
    return "\n".join(lines)


def _find_program(row, queue_dir, csv_dir, record):
    names = [row["file"], Path(row["file"]).name]
    cands = []
    for base in (queue_dir, csv_dir):
        if base:
            cands += [Path(base) / n for n in names]
    if record and record.get("path"):
        cands.append(Path(record["path"]))
    cands += [Path(row["file"])]
    for c in cands:
        if c.is_file():
            return c
    raise IngestError("cannot find the program for %s (looked for %s)"
                      % (row["id"], row["file"]))


def _source_line(row, record, doc):
    src = (record or {}).get("source") or ("model" if row["id"].startswith("m") else "random")
    meta = ((doc or {}).get("sources") or {}).get(src, {})
    if src == "model":
        return "model (prompt %s, sha256 %s)" % (meta.get("prompt_file") or "unknown",
                                                  meta.get("prompt_sha256") or "unknown")
    seed = meta.get("seed")
    return "random generator" + (" (seed %s)" % seed if seed is not None else "")


def header_for(row, record, doc, date):
    misses, releases = int(row["misses"]), int(row["releases"])
    delay, rule = int(row["max_delay_ns"]), int(row["rule_ns"])
    found = ("%d missed deadlines in %d releases; largest wakeup delay %s against a rule of %s (%s of the rule)"
             % (misses, releases, fmt_ms(delay), fmt_ms(rule), pct(delay, rule)))
    return [
        "# Found by the stress-test loop and confirmed on the VM; kept as a regression program.",
        "# what it found: " + found,
        "# date: " + date,
        "# source: " + _source_line(row, record, doc),
        "# fixed by: pending",
    ]


def ingest(csv_path, attacks_dir=None, prescreen_path=None, queue_dir=None,
           date=None, dry_run=False):
    """Save every confirmed break. Returns a list of dicts: id, status
    ("saved" or "duplicate"), path (or the path of the earlier copy)."""
    csv_path = Path(csv_path)
    attacks = Path(attacks_dir) if attacks_dir else ATTACKS_DIR
    date = date or datetime.date.today().isoformat()
    doc = json.loads(Path(prescreen_path).read_text(encoding="utf-8")) if prescreen_path else None
    records = {p["id"]: p for p in (doc or {}).get("programs", [])}

    existing = {}
    if attacks.is_dir():
        for f in sorted(attacks.glob("*.hog")):
            existing[normalized_body(f.read_text(encoding="utf-8"))] = f

    results = []
    number = next_number(attacks)      # counted locally so --dry-run numbers match a real run
    for row in read_vm_csv(csv_path):
        if not is_true(row["breach"]):
            continue
        record = records.get(row["id"])
        src = _find_program(row, queue_dir, csv_path.parent, record)
        original = src.read_text(encoding="utf-8")
        body = normalized_body(original)
        if body in existing:
            results.append({"id": row["id"], "status": "duplicate", "path": str(existing[body])})
            continue
        name = (record or {}).get("name") or _ID_PREFIX.sub("", src.stem)
        target = attacks / ("%03d-%s.hog" % (number, slug(name)))
        number += 1
        text = "\n".join(header_for(row, record, doc, date)) + "\n" + original.rstrip() + "\n"
        if not dry_run:
            attacks.mkdir(parents=True, exist_ok=True)
            target.write_text(text, encoding="utf-8")
            existing[body] = target
        results.append({"id": row["id"], "status": "saved", "path": str(target)})
    return results
