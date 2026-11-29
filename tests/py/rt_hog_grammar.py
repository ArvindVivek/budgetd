"""A pure-Python check of the hog language, written from target/core/hog.h.

Independent of the C parser on purpose: the random generator tests use it so
they run without any C build, and it is a second reading of the grammar.
`check(text)` returns a dict of totals, or raises HogSyntaxError / HogLimitError.
"""
import re

MAX_THREADS = 256
MAX_FORKS = 32
MAX_DEPTH = 8
PRIO_MIN, PRIO_MAX = 1, 62
MAX_NODES = 1024
MAX_TEXT = 65536
DUR_MIN_NS = 1000
DUR_MAX_NS = 60 * 1_000_000_000
NAME_MAX = 15


class HogSyntaxError(ValueError):
    pass


class HogLimitError(ValueError):
    pass


_TOKEN = re.compile(r"[0-9A-Za-z_.\-]+|[{};\n]")


def _tokens(text):
    toks = []
    for line in text.split("\n"):
        line = line.split("#", 1)[0]
        for t in _TOKEN.findall(re.sub(r"[ \t\r]", " ", line)):
            toks.append(t)
        leftover = _TOKEN.sub("", line).strip()
        if leftover:
            raise HogSyntaxError("unexpected character %r" % leftover[0])
        toks.append("\n")
    return toks


def _dur(tok):
    m = re.fullmatch(r"(\d+)(us|ms|s)", tok)
    if not m:
        raise HogSyntaxError("bad duration %r" % tok)
    ns = int(m.group(1)) * {"us": 1000, "ms": 1_000_000, "s": 1_000_000_000}[m.group(2)]
    if not DUR_MIN_NS <= ns <= DUR_MAX_NS:
        raise HogLimitError("duration out of range %r" % tok)
    return ns


def _num(tok, lo=1, hi=2 ** 31 - 1):
    if not re.fullmatch(r"\d+", tok):
        raise HogSyntaxError("bad number %r" % tok)
    v = int(tok)
    if not lo <= v <= hi:
        raise HogLimitError("number out of range %r" % tok)
    return v


class _P:
    def __init__(self, toks):
        self.t, self.i = toks, 0
        self.threads = self.forks = self.nodes = self.depth = 0
        self.sends = 0

    def peek(self):
        return self.t[self.i] if self.i < len(self.t) else None

    def take(self):
        tok = self.peek()
        if tok is None:
            raise HogSyntaxError("unexpected end of program")
        self.i += 1
        return tok

    def stmts(self, depth, mult, forever, in_block):
        while True:
            while self.peek() in ("\n", ";"):
                self.i += 1
            tok = self.peek()
            if tok is None:
                if in_block:
                    raise HogSyntaxError("unclosed {")
                return
            if tok == "}":
                if not in_block:
                    raise HogSyntaxError("stray }")
                self.i += 1
                return
            self.stmt(depth, mult, forever)
            if self.peek() not in ("\n", ";", "}", None):
                raise HogSyntaxError("junk after a statement: %r" % self.peek())

    def block(self, depth, mult, forever):
        if self.take() != "{":
            raise HogSyntaxError("expected {")
        if depth + 1 > MAX_DEPTH:
            raise HogLimitError("blocks nested too deep")
        self.depth = max(self.depth, depth + 1)
        self.stmts(depth + 1, mult, forever, True)

    def need_bounded(self, forever):
        if forever:
            raise HogLimitError("thread or process creation under repeat forever")

    def stmt(self, depth, mult, forever):
        kw = self.take()
        self.nodes += 1
        if self.nodes > MAX_NODES:
            raise HogLimitError("too many statements")
        if kw in ("spin", "sleep"):
            _dur(self.take())
        elif kw == "setprio":
            _num(self.take(), PRIO_MIN, PRIO_MAX)
        elif kw == "spawn":
            n = _num(self.take())
            self.need_bounded(forever)
            how = self.take()
            if how == "prio":
                _num(self.take(), PRIO_MIN, PRIO_MAX)
            elif how != "inherit":
                raise HogSyntaxError("expected inherit or prio")
            self.threads += mult * n
            if self.threads > MAX_THREADS:
                raise HogLimitError("too many threads")
            self.block(depth, mult * n, forever)
        elif kw == "thread":
            self.need_bounded(forever)
            self.threads += mult
            if self.threads > MAX_THREADS:
                raise HogLimitError("too many threads")
            self.block(depth, mult, forever)
        elif kw == "fork":
            n = _num(self.take())
            self.need_bounded(forever)
            self.forks += mult * n
            if self.forks > MAX_FORKS:
                raise HogLimitError("too many forks")
            self.block(depth, mult * n, forever)
        elif kw == "edge":
            _dur(self.take())
            _dur(self.take())
            _num(self.take())
        elif kw == "send":
            name = self.take()
            if not re.fullmatch(r"[A-Za-z0-9_\-]{1,%d}" % NAME_MAX, name):
                raise HogSyntaxError("bad server name %r" % name)
            n = self.take()
            if n != "forever":
                _num(n)
            _dur(self.take())
            self.sends = 1
        elif kw == "repeat":
            n = self.take()
            if n == "forever":
                self.block(depth, mult, True)
            else:
                self.block(depth, mult * _num(n), forever)
        else:
            raise HogSyntaxError("unknown statement %r" % kw)


def check(text):
    if len(text) > MAX_TEXT:
        raise HogLimitError("program too long")
    p = _P(_tokens(text))
    p.stmts(0, 1, False, False)
    return {"threads": p.threads, "forks": p.forks, "depth": p.depth,
            "sends": p.sends, "statements": p.nodes}
