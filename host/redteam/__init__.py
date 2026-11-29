"""The stress-test loop (design section 12).

A model (or a seeded random generator) writes workload programs in the hog
language. Each one is checked by the C parser, simulated, and queued for the
VM when it gets close to the bound. The VM judge decides; confirmed breaks are
saved as regression programs under tests/attacks/.

This file holds what every step shares: the repo root, the "batch" folder
format that connects `generate`/`random` to `prescreen`, and small helpers.
"""
import json
import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]

BATCH_FILE = "batch.json"


def slug(text, fallback="program", limit=32):
    """Lowercase letters, digits and dashes only, so it is safe in a file name."""
    s = re.sub(r"[^a-z0-9]+", "-", str(text).lower()).strip("-")[:limit].strip("-")
    return s or fallback


def one_line(text):
    return " ".join(str(text).split())


def hog_file_text(prog_id, entry):
    """A program with a short comment header (hog comments start with '#')."""
    head = ["# id: %s" % prog_id, "# name: %s" % one_line(entry.get("name", ""))]
    for key in ("idea", "leak"):
        if entry.get(key):
            head.append("# %s: %s" % (key, one_line(entry[key])))
    body = str(entry.get("program", "")).replace("\r\n", "\n").rstrip() + "\n"
    return "\n".join(head) + "\n" + body


def write_batch(out_dir, source, programs, **meta):
    """Write one folder per batch: batch.json plus one .hog file per program.

    `source` is "model" or "random". Program ids are m01, m02, ... or r01, ...
    Returns the metadata dict that was written.
    """
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    prefix = "m" if source == "model" else "r"
    entries = []
    for i, prog in enumerate(programs, 1):
        pid = "%s%02d" % (prefix, i)
        fname = "%s-%s.hog" % (pid, slug(prog.get("name", "")))
        (out / fname).write_text(hog_file_text(pid, prog), encoding="utf-8")
        entries.append({
            "id": pid,
            "name": one_line(prog.get("name", "")),
            "idea": one_line(prog.get("idea", "")),
            "leak": one_line(prog.get("leak", "")),
            "file": fname,
        })
    doc = {"source": source}
    doc.update(meta)
    doc["generated"] = len(entries)
    doc["programs"] = entries
    (out / BATCH_FILE).write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    return doc


def read_batch(batch_dir):
    """Read a batch folder; each program gets an absolute `path`."""
    d = Path(batch_dir)
    f = d / BATCH_FILE
    if not f.is_file():
        raise FileNotFoundError("%s is not a batch folder (no %s)" % (d, BATCH_FILE))
    doc = json.loads(f.read_text(encoding="utf-8"))
    for p in doc.get("programs", []):
        p["path"] = str((d / p["file"]).resolve())
    return doc
