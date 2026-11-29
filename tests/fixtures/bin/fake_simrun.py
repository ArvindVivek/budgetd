"""Stand-in for build/simrun, used by the Python tests through BUDGETD_SIMRUN.

Prints one JSON object in the shape of design 7.6 for `--hog FILE`. A line
`# fake-sim: delay_ns=N misses=N [rule_ns=N]` in the program sets the answer.
Without one, the delay is a fixed pseudo-random 30% to 109% of the rule, derived
from the program text, so a batch is spread across the queue threshold. A file
containing SIMFAIL makes it exit 2, like a simrun usage or parse error.
"""
import hashlib
import json
import re
import sys

B_NS = 7_200_000          # B with J0 = 0.2 ms (design 5.3 example)
ESCAPE_RULE_NS = 13_700_000   # B + S + P + R_cap


def main(argv):
    path = seconds = seed = None
    i = 0
    while i < len(argv):
        if argv[i] == "--hog":
            path = argv[i + 1]
            i += 2
        elif argv[i] == "--seconds":
            seconds = int(argv[i + 1])
            i += 2
        elif argv[i] == "--seed":
            seed = int(argv[i + 1])
            i += 2
        else:
            i += 1
    if path is None:
        print("usage: fake_simrun --hog FILE [--seconds N] [--seed N]", file=sys.stderr)
        return 2
    with open(path, encoding="utf-8") as f:
        text = f.read()
    if "SIMFAIL" in text:
        print("simrun: cannot run this program", file=sys.stderr)
        return 2

    escape = bool(re.search(r"\b(setprio|fork)\b|spawn\s+\d+\s+prio", text))
    rule = ESCAPE_RULE_NS if escape else B_NS
    m = re.search(r"#\s*fake-sim:(.*)", text)
    if m:
        kv = dict(p.split("=") for p in m.group(1).split())
        delay, misses = int(kv["delay_ns"]), int(kv.get("misses", 0))
        rule = int(kv.get("rule_ns", rule))
    else:
        frac = 30 + int(hashlib.sha256(text.encode()).hexdigest()[:8], 16) % 80
        delay, misses = rule * frac // 100, 0
    seconds = seconds or 10
    print(json.dumps({
        "name": "S2", "seed": seed or 1, "seconds": seconds, "releases": seconds * 100,
        "misses": misses, "max_delay_ns": delay, "bound_ns": B_NS, "rule_ns": rule,
        "pass": not (misses > 0 or delay > rule), "breach": misses > 0 or delay > rule,
        "escape_type": escape, "demotions": 0, "escapes": 0, "max_reaction_ns": 0,
        "poll": False}))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
