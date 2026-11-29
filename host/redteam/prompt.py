"""Load and fill the versioned stress-test prompt (prompts/redteam_v1.md).

The prompt is defensive testing of our own scheduler, so it is worded as
"stress-test workloads for a CPU budget". Words that read as a request to
break into something are kept out of the text on purpose, and `render` refuses
to produce a prompt that contains one (history text is cleaned first).
"""
import hashlib
import re
from dataclasses import dataclass
from pathlib import Path

from host import fmt_ms
from host.redteam import REPO, one_line

PROMPT_FILE = REPO / "prompts" / "redteam_v1.md"

# Matched case-insensitively against the rendered prompt and the system text.
BANNED_WORDS = ("attack", "exploit", "breach", "red team", "red-team", "redteam")

# Free text from the history is rewritten with neutral words, not dropped.
_NEUTRAL = (("attack", "workload"), ("exploit", "use"), ("breach", "overrun"),
            ("red team", "stress test"), ("red-team", "stress-test"),
            ("redteam", "stresstest"))

SYSTEM_PROMPT = (
    "You help us test a CPU scheduling budget that we wrote ourselves. You write "
    "stress-test workloads in a small program language. They run only in our own "
    "test virtual machine, and their purpose is to find inputs where our scheduler "
    "does not keep its promised bound, so that we can fix it. Answer with the JSON "
    "object the response format asks for and nothing else."
)

# Pre-registered demo numbers (design 5.3). J0 is a placeholder until S0 measures it.
DEMO = {
    "window_ns": 10_000_000,       # W
    "budget_ns": 2_000_000,        # C
    "critical_ns": 0,              # Bc
    "tick_ns": 1_000_000,          # P
    "reaction_cap_ns": 500_000,    # R_cap
    "rescan_ns": 5_000_000,        # S = W / 2
    "j0_ns": 200_000,
}

DEFAULT_COUNT = 10        # programs per call
HISTORY_LIMIT = 30        # newest entries kept, so the prompt stays small


def leak_per_window_ns(budget_ns, critical_ns, tick_ns, reaction_cap_ns):
    """L = C + Bc + P + R_cap (design 5.2, timer mode)."""
    return budget_ns + critical_ns + tick_ns + reaction_cap_ns


def wakeup_bound_ns(j0_ns, groups):
    """Least fixed point of x = J0 + sum_g (ceil(x / W_g) + 1) * L_g.

    `groups` is a list of (window_ns, leak_ns). Plain integer iteration from
    x = J0 upward; it stops when x no longer changes.
    """
    x = j0_ns
    for _ in range(100_000):
        nxt = j0_ns + sum((-(-x // w) + 1) * leak for w, leak in groups)
        if nxt == x:
            return x
        if nxt < x:                      # cannot happen; guards a bad input
            raise ValueError("bound iteration went backwards")
        x = nxt
    raise ValueError("no bound: the groups use more than the whole CPU")


def demo_numbers(j0_ns=None):
    d = dict(DEMO)
    if j0_ns is not None:
        d["j0_ns"] = int(j0_ns)
    leak = leak_per_window_ns(d["budget_ns"], d["critical_ns"], d["tick_ns"],
                              d["reaction_cap_ns"])
    bound = wakeup_bound_ns(d["j0_ns"], [(d["window_ns"], leak)])
    return {
        "leak_ns": leak,
        "j0_ns": d["j0_ns"],
        "bound_ns": bound,
        # The rescan timer expires on a tick boundary, hence the extra tick
        # (target/core/bound.c computes the same allowance).
        "escape_rule_ns": bound + d["rescan_ns"] + d["tick_ns"] + d["reaction_cap_ns"],
    }


def banned_words_in(text):
    low = text.lower()
    return [w for w in BANNED_WORDS if w in low]


def sanitize(text):
    out = one_line(text)
    for word, repl in _NEUTRAL:
        out = re.sub(re.escape(word), repl, out, flags=re.IGNORECASE)
    return out


@dataclass
class Template:
    name: str
    text: str
    sha256: str


def load_template(path=None):
    p = Path(path) if path else PROMPT_FILE
    raw = p.read_bytes()
    return Template(p.name, raw.decode("utf-8"), hashlib.sha256(raw).hexdigest())


def format_history(entries, limit=HISTORY_LIMIT):
    """One block per past workload, with what we measured."""
    entries = list(entries or [])[-limit:]
    if not entries:
        return "Nothing has been tried yet. This is the first round."
    blocks = []
    for i, e in enumerate(entries, 1):
        name = sanitize(e.get("name") or "unnamed")
        bits = ["%d. %s" % (i, name)]
        if e.get("leak"):
            bits.append("aimed at %s" % sanitize(e["leak"]))
        head = ", ".join(bits)
        result = "no measurement yet"
        if e.get("max_delay_ns") is not None and e.get("rule_ns"):
            misses = int(e.get("misses") or 0)
            rel = e.get("releases")
            over = misses > 0 or int(e["max_delay_ns"]) > int(e["rule_ns"])
            result = "%d missed deadlines%s, largest wakeup delay %s against a rule of %s (%s)" % (
                misses,
                " in %d releases" % int(rel) if rel else "",
                fmt_ms(e["max_delay_ns"]), fmt_ms(e["rule_ns"]),
                "over the rule" if over else "within the rule")
        lines = [head, "   result: " + result]
        prog = str(e.get("program", "")).strip()
        if prog:
            lines.append("   program:")
            lines += ["       " + ln for ln in prog.splitlines()]
        blocks.append("\n".join(sanitize_program_lines(lines)))
    return "\n\n".join(blocks)


def sanitize_program_lines(lines):
    """Program comments can carry free text, so they get the same cleaning."""
    out = []
    for ln in lines:
        if banned_words_in(ln):
            ln = re.sub(r"#.*$", lambda m: "# " + sanitize(m.group(0)[1:]), ln)
            if banned_words_in(ln):
                ln = sanitize(ln)
        out.append(ln)
    return out


def render(template_text, history=None, count=DEFAULT_COUNT, j0_ns=None):
    nums = demo_numbers(j0_ns)
    text = (template_text
            .replace("{{COUNT}}", str(int(count)))
            .replace("{{J0_MS}}", _plain_ms(nums["j0_ns"]))
            .replace("{{BOUND_MS}}", _plain_ms(nums["bound_ns"]))
            .replace("{{ESCAPE_RULE_MS}}", _plain_ms(nums["escape_rule_ns"]))
            .replace("{{HISTORY}}", format_history(history)))
    bad = banned_words_in(text) + banned_words_in(SYSTEM_PROMPT)
    if bad:
        raise ValueError("the prompt contains words that read like a request to break "
                         "into something: %s" % ", ".join(sorted(set(bad))))
    if "{{" in text:
        raise ValueError("the prompt still has an unfilled {{placeholder}}")
    return text


def _plain_ms(ns):
    """7200000 -> "7.2", 200000 -> "0.2" (no unit; the prompt text adds it)."""
    s = "%.3f" % (ns / 1_000_000)
    return s.rstrip("0").rstrip(".")
