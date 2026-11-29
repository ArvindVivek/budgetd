"""Stand-in for build/hogcheck, used by the Python tests through BUDGETD_HOGCHECK.

It prints the `--json` shape of design 7.6 without parsing the language. A file
containing the word BADSYNTAX is rejected as a syntax error, TOOMANY as a limit
error; anything else passes.
"""
import json
import sys


def main(argv):
    args = [a for a in argv if a != "--json"]
    if not args:
        print("usage: fake_hogcheck [--json] FILE ...", file=sys.stderr)
        return 2
    rc = 0
    for path in args:
        with open(path, encoding="utf-8") as f:
            text = f.read()
        if "BADSYNTAX" in text:
            out = {"file": path, "ok": False, "line": 1, "col": 1, "kind": "syntax",
                   "error": "unknown statement 'BADSYNTAX'"}
        elif "TOOMANY" in text:
            out = {"file": path, "ok": False, "line": 1, "col": 1, "kind": "limit",
                   "error": "the program would start more than 256 threads"}
        else:
            out = {"file": path, "ok": True, "threads": 0, "forks": 0, "depth": 0,
                   "sends": 1 if "send " in text else 0, "min_prio": 0, "max_prio": 0}
        if not out["ok"]:
            rc = 1
        print(json.dumps(out))
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
