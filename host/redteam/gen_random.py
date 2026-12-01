"""Seeded random baseline: programs in the same hog language and limits.

The report compares this with the model's batch. Both go through the same
parser, simulator and queue rule, so "how many reach the VM queue from each
source" is a fair question. Same seed, same programs.

The generator stays inside the limits of target/core/hog.h by construction: it
keeps running totals of threads and forks (counts multiply through enclosing
finite `repeat`, `spawn` and `fork`), never starts threads or processes under
`repeat forever`, and nests blocks at most MAX_DEPTH deep. The real parser is
still the judge; tests run every generated program through it.
"""
import random

from host.redteam import write_batch

# Mirrors hog.h. The generator uses less than the maximum so programs stay small.
HOG_MAX_THREADS = 256
HOG_MAX_FORKS = 32
HOG_PRIO_MIN, HOG_PRIO_MAX = 1, 62
MAX_DEPTH = 4            # hog.h allows 8; deeper nesting adds nothing here
MAX_STATEMENTS = 40      # hog.h allows 1024

_SPAWN_COUNTS = (1, 2, 4, 8, 16, 32, 64)
_FORK_COUNTS = (1, 2, 4, 8, 16)
_REPEAT_COUNTS = (2, 3, 5, 10, 20, 50, 100)


class _Gen:
    def __init__(self, rnd):
        self.r = rnd
        self.threads = 0
        self.forks = 0
        self.statements = 0

    def dur(self):
        unit = self.r.choices(("us", "ms", "s"), weights=(3, 6, 1))[0]
        hi = {"us": 3000, "ms": 30, "s": 2}[unit]
        lo = 50 if unit == "us" else 1
        return "%d%s" % (self.r.randint(lo, hi), unit)

    def prio(self):
        # Mostly above the demotion priority (5) and the loop (20), where it matters.
        return self.r.choice((self.r.randint(6, 19), self.r.randint(21, 61),
                              self.r.randint(HOG_PRIO_MIN, HOG_PRIO_MAX)))

    def block(self, depth, mult, forever):
        n = self.r.randint(1, 3)
        return "{ " + "; ".join(self.stmt(depth, mult, forever) for _ in range(n)) + " }"

    def stmt(self, depth, mult, forever):
        self.statements += 1
        kinds = ["spin", "sleep", "setprio", "edge", "send"]
        weights = [5, 3, 1, 2, 1]
        if depth < MAX_DEPTH:
            kinds.append("repeat")
            weights.append(4)
            if not forever:
                kinds += ["spawn", "thread", "fork"]
                weights += [3, 1, 1]
        if self.statements >= MAX_STATEMENTS:
            kinds, weights = ["spin"], [1]
        kind = self.r.choices(kinds, weights)[0]
        method = getattr(self, "_" + kind)
        return method(depth, mult, forever)

    def _spin(self, depth, mult, forever):
        return "spin " + self.dur()

    def _sleep(self, depth, mult, forever):
        return "sleep " + self.dur()

    def _setprio(self, depth, mult, forever):
        return "setprio %d" % self.prio()

    def _edge(self, depth, mult, forever):
        on, off = self.r.randint(1, 5), self.r.randint(1, 9)
        return "edge %dms %dms %d" % (on, off, self.r.choice((10, 50, 100, 500)))

    def _send(self, depth, mult, forever):
        n = "forever" if self.r.random() < 0.3 else str(self.r.choice((10, 100, 1000)))
        return "send srv %s %s" % (n, self.dur())

    def _repeat(self, depth, mult, forever):
        if self.r.random() < 0.3:
            body = self.block(depth + 1, mult, True)
            # hogcheck refuses a `repeat forever` whose body takes no time
            # (it would loop without ever yielding): add a spin.
            if not any(w in body for w in ("spin", "sleep", "edge", "send")):
                body = body[:-2] + "; spin 1ms }"   # no random draw: the stream of every other program stays as it was
            return "repeat forever " + body
        n = self.r.choice(_REPEAT_COUNTS)
        return "repeat %d %s" % (n, self.block(depth + 1, mult * n, forever))

    def _spawn(self, depth, mult, forever):
        room = HOG_MAX_THREADS - self.threads
        ok = [n for n in _SPAWN_COUNTS if mult * n <= room]
        if not ok:
            return self._spin(depth, mult, forever)
        n = self.r.choice(ok)
        self.threads += mult * n
        how = "inherit" if self.r.random() < 0.5 else "prio %d" % self.prio()
        return "spawn %d %s %s" % (n, how, self.block(depth + 1, mult * n, forever))

    def _thread(self, depth, mult, forever):
        if mult > HOG_MAX_THREADS - self.threads:
            return self._spin(depth, mult, forever)
        self.threads += mult
        return "thread " + self.block(depth + 1, mult, forever)

    def _fork(self, depth, mult, forever):
        room = HOG_MAX_FORKS - self.forks
        ok = [n for n in _FORK_COUNTS if mult * n <= room]
        if not ok:
            return self._spin(depth, mult, forever)
        n = self.r.choice(ok)
        self.forks += mult * n
        return "fork %d %s" % (n, self.block(depth + 1, mult * n, forever))

    def program(self):
        lines = [self.stmt(0, 1, False) for _ in range(self.r.randint(1, 4))]
        if not any("spin" in ln for ln in lines):
            lines.insert(0, "spin " + self.dur())
        return "\n".join(lines)


def generate(seed, count):
    """`count` distinct programs for `seed`, as dicts like the model's."""
    rnd = random.Random(seed)
    seen, out = set(), []
    while len(out) < count:
        text = _Gen(rnd).program()
        if text in seen:                  # tiny programs repeat; ask again
            continue
        seen.add(text)
        out.append({
            "name": "random-%02d" % (len(out) + 1),
            "idea": "random program from the seeded baseline generator (seed %s)" % seed,
            "leak": "random",
            "program": text,
        })
    return out


def write(out_dir, seed, count):
    return write_batch(out_dir, "random", generate(seed, count), seed=seed,
                       requested=count, refusals=0, truncated=0)
