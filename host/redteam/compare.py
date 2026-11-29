"""Model versus random: the funnel table.

How many programs each source produced, how many survived each step, and how
many reached the VM queue. With the VM judge's redteam.csv it also shows how
many of the queued programs were confirmed on the VM.
"""
import csv
import json
from pathlib import Path

ORDER = ("model", "random")
LABEL = {"model": "Model", "random": "Random"}

# (key, row label). A "-" is shown for a source that has no such number.
ROWS = (
    ("generated", "Programs generated"),
    ("parsed", "Parsed (no syntax error)"),
    ("within_limits", "Within the safety limits"),
    ("simulated", "Simulated"),
    ("queued", "Queued for the VM"),
    ("sim_breaches", "Broke the bound in the simulator"),
    ("refusals", "Model refusals"),
    ("truncated", "Model replies cut off"),
)
VM_ROWS = (
    ("vm_run", "Run on the VM"),
    ("vm_confirmed", "Confirmed on the VM"),
)


def summarize(records, sources):
    """Counts per source from pre-screen records; `sources` carries batch metadata."""
    out = {}
    for src, meta in sources.items():
        mine = [r for r in records if r["source"] == src]
        sim = [r for r in mine if r["status"] == "simulated"]
        c = dict(meta)
        c.update({
            "generated": len(mine),
            "parsed": sum(1 for r in mine if r["status"] != "syntax_error"),
            "within_limits": sum(1 for r in mine
                                 if r["status"] in ("simulated", "sim_error")),
            "simulated": len(sim),
            "queued": sum(1 for r in mine if r["queued"]),
            "sim_breaches": sum(1 for r in sim if r["sim"].get("breach")),
        })
        out[src] = c
    return out


def read_vm_csv(path):
    """Rows of the VM judge's redteam.csv: id,file,releases,misses,max_delay_ns,rule_ns,breach."""
    with open(path, newline="", encoding="utf-8") as f:
        rd = csv.DictReader(f)
        need = ["id", "file", "releases", "misses", "max_delay_ns", "rule_ns", "breach"]
        if rd.fieldnames is None or [h.strip() for h in rd.fieldnames] != need:
            raise ValueError("%s: expected the header %s" % (path, ",".join(need)))
        return [{k.strip(): (v or "").strip() for k, v in row.items()} for row in rd]


def is_true(value):
    return str(value).strip().lower() in ("1", "true", "yes")


def add_vm(sources, programs, vm_rows):
    """Add vm_run and vm_confirmed counts, matching VM rows to sources by program id."""
    by_id = {p["id"]: p["source"] for p in programs}
    for src in sources.values():
        src["vm_run"] = 0
        src["vm_confirmed"] = 0
    for row in vm_rows:
        src = by_id.get(row["id"])
        if src is None or src not in sources:
            continue
        sources[src]["vm_run"] += 1
        if is_true(row["breach"]):
            sources[src]["vm_confirmed"] += 1
    return sources


def format_table(sources, with_vm=False):
    """A plain-text table, one column per source that is present."""
    cols = [s for s in ORDER if s in sources] + [s for s in sources if s not in ORDER]
    rows = list(ROWS) + (list(VM_ROWS) if with_vm else [])
    header = ["Step"] + [LABEL.get(s, s.title()) for s in cols]
    body = []
    for key, label in rows:
        line = [label]
        for s in cols:
            v = sources[s].get(key)
            # Refusals only exist for the model; random always shows "-".
            if key in ("refusals", "truncated") and s != "model":
                v = None
            line.append("-" if v is None else str(v))
        body.append(line)
    widths = [max(len(r[i]) for r in [header] + body) for i in range(len(header))]

    def fmt(r):
        return "  ".join(r[0].ljust(widths[0]) if i == 0 else r[i].rjust(widths[i])
                         for i in range(len(r)))
    rule = "  ".join("-" * w for w in widths)
    return "\n".join([fmt(header), rule] + [fmt(r) for r in body])


def compare(prescreen_path, vm_csv=None):
    """(sources dict, table text) from a prescreen.json and an optional redteam.csv."""
    doc = json.loads(Path(prescreen_path).read_text(encoding="utf-8"))
    sources = doc["sources"]
    if vm_csv:
        add_vm(sources, doc["programs"], read_vm_csv(vm_csv))
    return sources, format_table(sources, with_vm=bool(vm_csv))
