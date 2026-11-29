"""Command line: python3 -m host.redteam generate|random|prescreen|ingest|compare"""
import argparse
import json
import logging
import sys
from pathlib import Path

from host.redteam import compare as comparemod
from host.redteam import gen_random, ingest as ingestmod, prescreen as prescreenmod
from host.redteam import read_batch, write_batch
from host.redteam.client import DEFAULT_MODEL, LiveModeError, RedteamClient
from host.redteam.prompt import DEFAULT_COUNT

DESCRIPTION = """\
Stress-test loop for Budgetd. A model (or a random generator) writes workload
programs; each is checked, simulated, and queued for the VM when it gets close
to the promised bound. Confirmed breaks are saved as regression programs.

Typical round, on the Mac:
  generate   write a batch of programs from the model (recorded replies by default)
  random     write the same number of random programs, as a baseline
  prescreen  check and simulate both batches, and write the VM queue
  compare    show how many programs from each source reached the queue
After the VM run:
  ingest     save the confirmed breaks into tests/attacks/
"""


def _history(path):
    if not path:
        return []
    doc = json.loads(Path(path).read_text(encoding="utf-8"))
    return doc.get("history", []) if isinstance(doc, dict) else doc


def cmd_generate(a):
    client = RedteamClient(live=a.live, model=a.model)
    res = client.generate(history=_history(a.history), count=a.count, calls=a.calls,
                          fixtures=a.fixture, j0_ns=a.j0_ns)
    meta = write_batch(a.out, "model", res.programs, **res.meta())
    c = res.counts
    print("Wrote %d programs to %s (%s mode, %d call%s)." % (
        meta["generated"], a.out, res.mode, c.calls, "" if c.calls == 1 else "s"))
    print("Refused: %d. Cut off by the length limit: %d. Unusable: %d."
          % (c.refusals, c.truncated, c.invalid))
    print("Prompt: %s (sha256 %s)" % (res.prompt_file, res.prompt_sha256))
    return 0


def cmd_random(a):
    count = a.count
    if a.like:
        count = read_batch(a.like)["generated"]
    meta = gen_random.write(a.out, a.seed, count)
    print("Wrote %d random programs (seed %d) to %s." % (meta["generated"], a.seed, a.out))
    return 0


def cmd_prescreen(a):
    doc = prescreenmod.prescreen(a.batches, a.out, seconds=a.seconds, seed=a.seed)
    print(comparemod.format_table(doc["sources"]))
    print()
    print("%d program%s queued for the VM: %s" % (
        len(doc["queue"]), "" if len(doc["queue"]) == 1 else "s",
        Path(a.out) / prescreenmod.QUEUE_DIR))
    print("Details: %s" % (Path(a.out) / prescreenmod.RESULT_FILE))
    return 0


def cmd_ingest(a):
    results = ingestmod.ingest(a.csv, attacks_dir=a.attacks_dir, prescreen_path=a.prescreen,
                               queue_dir=a.queue, date=a.date, dry_run=a.dry_run)
    if not results:
        print("No confirmed breaks in %s; nothing saved." % a.csv)
    for r in results:
        if r["status"] == "saved":
            print("%s %s" % ("Would save" if a.dry_run else "Saved", r["path"]))
        else:
            print("%s is already saved as %s" % (r["id"], r["path"]))
    return 0


def cmd_compare(a):
    sources, table = comparemod.compare(a.prescreen_json, a.vm)
    print(json.dumps(sources, indent=2) if a.json else table)
    return 0


def build_parser():
    p = argparse.ArgumentParser(
        prog="python3 -m host.redteam", description=DESCRIPTION,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True, metavar="COMMAND")

    g = sub.add_parser("generate", help="ask the model for a batch of workload programs",
                       description="Ask the model for a batch of workload programs. By "
                       "default it replays recorded replies from tests/fixtures/redteam/ "
                       "and makes no network call. --live calls the model for real and "
                       "needs the ANTHROPIC_API_KEY environment variable.")
    g.add_argument("--out", required=True, help="folder for the batch (programs and batch.json)")
    g.add_argument("--live", action="store_true",
                   help="call the model for real (needs ANTHROPIC_API_KEY; costs money)")
    g.add_argument("--model", default=DEFAULT_MODEL, help="model name (default: %(default)s)")
    g.add_argument("--history", help="JSON file with the workloads tried before and what "
                   "was measured; it goes into the prompt")
    g.add_argument("--count", type=int, default=DEFAULT_COUNT,
                   help="programs asked for per call (default: %(default)s)")
    g.add_argument("--calls", type=int, default=1, help="number of live calls (default: 1)")
    g.add_argument("--fixture", action="append", metavar="NAME",
                   help="replay only this recorded reply (can repeat); default is all of them")
    g.add_argument("--j0-ns", type=int, default=None,
                   help="measured loop jitter in ns for the bound in the prompt "
                   "(default: the 0.2 ms placeholder)")
    g.set_defaults(func=cmd_generate)

    r = sub.add_parser("random", help="write random programs as a baseline",
                       description="Write seeded random programs in the same language and "
                       "limits. The same seed always gives the same programs.")
    r.add_argument("--out", required=True, help="folder for the batch")
    r.add_argument("--seed", type=int, default=1, help="random seed (default: %(default)s)")
    grp = r.add_mutually_exclusive_group()
    grp.add_argument("--count", type=int, default=DEFAULT_COUNT,
                     help="number of programs (default: %(default)s)")
    grp.add_argument("--like", metavar="BATCH", help="make as many programs as this "
                     "model batch folder has")
    r.set_defaults(func=cmd_random)

    s = sub.add_parser("prescreen", help="check and simulate batches, and write the VM queue",
                       description="Check each program with hogcheck, run it in the "
                       "simulator, and queue it for the VM when the simulator breaks the "
                       "bound or the largest delay is above 80%% of the rule. Tools come "
                       "from $BUDGETD_BUILD (default build/), or $BUDGETD_HOGCHECK and "
                       "$BUDGETD_SIMRUN.")
    s.add_argument("batches", nargs="+", metavar="BATCH", help="batch folders (one per source)")
    s.add_argument("--out", required=True, help="folder for prescreen.json and queue/")
    s.add_argument("--seconds", type=int, default=10, help="simulated seconds (default: %(default)s)")
    s.add_argument("--seed", type=int, default=1, help="simulator seed (default: %(default)s)")
    s.set_defaults(func=cmd_prescreen)

    i = sub.add_parser("ingest", help="save confirmed VM breaks into tests/attacks/",
                       description="Read the VM judge's redteam.csv and save each program "
                       "with breach set as the next tests/attacks/NNN-name.hog, with a "
                       "header that says what it found.")
    i.add_argument("csv", help="redteam.csv from the VM judge")
    i.add_argument("--prescreen", help="prescreen.json, to name programs and record their source")
    i.add_argument("--queue", help="folder with the queued .hog files (default: next to the csv)")
    i.add_argument("--attacks-dir", help="where to save (default: tests/attacks/)")
    i.add_argument("--date", help="date for the header, YYYY-MM-DD (default: today)")
    i.add_argument("--dry-run", action="store_true", help="show what would be saved; write nothing")
    i.set_defaults(func=cmd_ingest)

    c = sub.add_parser("compare", help="show model versus random",
                       description="Show how many programs from each source were generated, "
                       "parsed, simulated and queued. With --vm, also how many were "
                       "confirmed on the VM.")
    c.add_argument("prescreen_json", help="prescreen.json")
    c.add_argument("--vm", help="redteam.csv from the VM judge")
    c.add_argument("--json", action="store_true", help="print the numbers as JSON")
    c.set_defaults(func=cmd_compare)
    return p


def main(argv=None):
    logging.basicConfig(level=logging.WARNING, format="%(message)s")
    args = build_parser().parse_args(argv)
    try:
        return args.func(args)
    except (LiveModeError, prescreenmod.ToolError, ingestmod.IngestError,
            FileNotFoundError, ValueError) as e:
        print("error: %s" % e, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
