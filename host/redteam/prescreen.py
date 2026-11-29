"""Pre-screen (design section 12, step 3): decide what is worth a VM run.

For every program in one or more batch folders:

1. `hogcheck --json` rejects bad syntax and programs over a safety limit.
2. `simrun --hog FILE --seconds N --seed S` runs it in the simulator.
3. The program is queued for the VM when the simulator says the bound was
   broken, or when the largest delay is above 80% of the rule (a near miss in
   the simulator can be a real miss on the VM, which adds noise the simulator
   does not have).

Both tools are resolved from $BUDGETD_BUILD (default build/), or from
$BUDGETD_HOGCHECK / $BUDGETD_SIMRUN. A tool that ends in .py is run with the
current Python, which is how the tests stand in for the C binaries.
"""
import json
import os
import subprocess
import sys
from pathlib import Path

from host.redteam import REPO, read_batch
from host.redteam import compare as comparemod

# Queue when max_delay_ns > 0.8 * rule_ns. Integer form: delay * 10 > rule * 8.
QUEUE_NUM, QUEUE_DEN = 8, 10

TOOL_TIMEOUT_S = 300

QUEUE_DIR = "queue"
RESULT_FILE = "prescreen.json"


class ToolError(RuntimeError):
    """A host tool is missing or answered in a way we cannot read."""


def _absolute(p):
    p = Path(p)
    if p.is_absolute():
        return p
    here = Path.cwd() / p
    return here if here.exists() else REPO / p


def resolve_tool(name, environ=None):
    env = os.environ if environ is None else environ
    override = env.get("BUDGETD_" + name.upper())
    p = _absolute(override if override else Path(env.get("BUDGETD_BUILD") or "build") / name)
    if not p.is_file():
        raise ToolError("cannot find %s at %s. Build it with `make tools`, or set "
                        "BUDGETD_%s to its path." % (name, p, name.upper()))
    return p


def _run(tool, args):
    cmd = ([sys.executable, str(tool)] if str(tool).endswith(".py") else [str(tool)]) + args
    return subprocess.run(cmd, capture_output=True, text=True, timeout=TOOL_TIMEOUT_S)


def _last_json(text):
    for line in reversed(text.splitlines()):
        line = line.strip()
        if line.startswith("{"):
            return json.loads(line)
    return None


def hogcheck(tool, path):
    """The hogcheck --json object for one file."""
    r = _run(tool, ["--json", str(path)])
    if r.returncode not in (0, 1):
        raise ToolError("hogcheck failed (exit %d): %s" % (r.returncode, r.stderr.strip()[:200]))
    try:
        doc = _last_json(r.stdout)
    except ValueError:
        doc = None
    if doc is None:
        raise ToolError("hogcheck printed no JSON for %s" % path)
    return doc


def simulate(tool, path, seconds, seed):
    """The simrun --hog JSON object, or None with an error text when simrun fails."""
    r = _run(tool, ["--hog", str(path), "--seconds", str(seconds), "--seed", str(seed)])
    if r.returncode != 0:
        return None, (r.stderr.strip() or "simrun exited with %d" % r.returncode)[:200]
    try:
        doc = _last_json(r.stdout)
    except ValueError:
        doc = None
    if doc is None:
        return None, "simrun printed no JSON"
    return doc, None


def should_queue(sim):
    """(queue?, reason) for a simrun result."""
    if sim.get("breach"):
        return True, "simulator breach"
    delay, rule = int(sim.get("max_delay_ns", 0)), int(sim.get("rule_ns", 0))
    if rule > 0 and delay * QUEUE_DEN > rule * QUEUE_NUM:
        return True, "delay above 80% of the rule"
    return False, None


def screen_program(prog, source, hog_tool, sim_tool, seconds, seed):
    rec = {"id": prog["id"], "source": source, "name": prog["name"],
           "file": prog["file"], "path": prog["path"], "status": None,
           "error": None, "sim": None, "queued": False, "reason": None}
    check = hogcheck(hog_tool, prog["path"])
    if not check.get("ok"):
        rec["status"] = "over_limit" if check.get("kind") == "limit" else "syntax_error"
        rec["error"] = "%s:%s %s" % (check.get("line"), check.get("col"), check.get("error"))
        return rec
    sim, err = simulate(sim_tool, prog["path"], seconds, seed)
    if sim is None:
        rec["status"], rec["error"] = "sim_error", err
        return rec
    rec["status"], rec["sim"] = "simulated", sim
    rec["queued"], rec["reason"] = should_queue(sim)
    return rec


def prescreen(batch_dirs, out_dir, seconds=10, seed=1, environ=None):
    """Screen every batch folder, write the queue folder and prescreen.json."""
    hog_tool = resolve_tool("hogcheck", environ)
    sim_tool = resolve_tool("simrun", environ)
    out = Path(out_dir)
    queue = out / QUEUE_DIR
    queue.mkdir(parents=True, exist_ok=True)

    records, sources = [], {}
    for bdir in batch_dirs:
        batch = read_batch(bdir)
        src = batch["source"]
        meta = sources.setdefault(src, {
            "batches": 0, "refusals": 0, "truncated": 0,
            "prompt_file": batch.get("prompt_file"),
            "prompt_sha256": batch.get("prompt_sha256"),
            "model": batch.get("model"), "mode": batch.get("mode"),
            "seed": batch.get("seed")})
        meta["batches"] += 1
        meta["refusals"] += int(batch.get("refusals") or 0)
        meta["truncated"] += int(batch.get("truncated") or 0)
        for prog in batch["programs"]:
            if any(r["id"] == prog["id"] for r in records):
                raise ValueError("program id %s appears twice; screen one batch per "
                                 "source at a time" % prog["id"])
            records.append(screen_program(prog, src, hog_tool, sim_tool, seconds, seed))

    queued = []
    for rec in records:
        if rec["queued"]:
            text = Path(rec["path"]).read_text(encoding="utf-8")
            (queue / (rec["id"] + ".hog")).write_text(text, encoding="utf-8")
            queued.append(rec["id"])
    (queue / "queue.txt").write_text("".join(i + ".hog\n" for i in queued), encoding="utf-8")

    doc = {
        "seconds": seconds, "seed": seed,
        "hogcheck": str(hog_tool), "simrun": str(sim_tool),
        "queue_rule": "breach, or max_delay_ns > 0.8 * rule_ns",
        "sources": comparemod.summarize(records, sources),
        "programs": records, "queue": queued,
    }
    (out / RESULT_FILE).write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    return doc
