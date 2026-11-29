"""The model client for the stress-test loop (design section 12).

Two modes:

- Fixture mode (the default, and the only mode the tests use) replays recorded
  response bodies from tests/fixtures/redteam/*.json. It never imports the
  `anthropic` package and never opens a network connection.
- Live mode needs both `live=True` (the --live flag) and ANTHROPIC_API_KEY in
  the environment. The SDK is imported inside the live path only.

Either way the model's reply is checked the same way: the response is parsed
into programs, and refusals, cut-off replies and unusable replies are counted
instead of raised, so one bad call cannot stop a batch.
"""
import json
import logging
import os
from dataclasses import dataclass, field
from pathlib import Path

from host.redteam import REPO, one_line
from host.redteam import prompt as promptmod

log = logging.getLogger("budgetd.redteam")

DEFAULT_MODEL = "claude-opus-5-5"

# Server-side fallback re-runs a refused request on another model. It retries
# refusals only, not 429/529; those keep the SDK's own default retry behavior.
FALLBACK_BETA = "server-side-fallback-2026-07-01"

# Thinking is always on for this model (omit it or send adaptive; "disabled" is a
# 400). Depth is set by effort, whose default on this model is "medium". One
# call a round, and hard workloads are the point, so ask for "high".
EFFORT = "high"

# Non-streaming ceiling the SDK accepts without a long-request timeout. Ten
# short programs plus thinking fit with a wide margin.
MAX_TOKENS = 16000

FIXTURE_DIR = REPO / "tests" / "fixtures" / "redteam"

PROGRAM_KEYS = ("name", "idea", "leak", "program")


def response_schema():
    """Structured-output schema: every object closed, every key required, and no
    numeric or string constraints (the API does not accept them)."""
    return {
        "type": "object",
        "properties": {
            "programs": {
                "type": "array",
                "items": {
                    "type": "object",
                    "properties": {k: {"type": "string"} for k in PROGRAM_KEYS},
                    "required": list(PROGRAM_KEYS),
                    "additionalProperties": False,
                },
            },
        },
        "required": ["programs"],
        "additionalProperties": False,
    }


class LiveModeError(RuntimeError):
    """Live mode was asked for but is not allowed, or cannot run."""


@dataclass
class Counts:
    calls: int = 0
    refusals: int = 0
    truncated: int = 0       # stop_reason max_tokens
    invalid: int = 0         # reply that is not the expected JSON, or another stop reason
    extra_dropped: int = 0   # programs beyond the requested number


@dataclass
class BatchResult:
    programs: list = field(default_factory=list)
    counts: Counts = field(default_factory=Counts)
    mode: str = "fixture"
    model: str = DEFAULT_MODEL
    prompt_file: str = ""
    prompt_sha256: str = ""
    requested: int = 0
    replayed: list = field(default_factory=list)    # fixture file names
    usage: dict = field(default_factory=dict)       # token totals, live mode only

    def meta(self):
        c = self.counts
        m = {
            "mode": self.mode, "model": self.model,
            "prompt_file": self.prompt_file, "prompt_sha256": self.prompt_sha256,
            "requested": self.requested, "calls": c.calls, "refusals": c.refusals,
            "truncated": c.truncated, "invalid": c.invalid,
            "extra_dropped": c.extra_dropped,
        }
        if self.replayed:
            m["fixtures"] = list(self.replayed)
        if self.usage:
            m["usage"] = dict(self.usage)
        return m


def _as_dict(resp):
    """A response body as plain dicts: a recorded fixture already is one; an SDK
    response object has model_dump()."""
    if isinstance(resp, dict):
        return resp
    dump = getattr(resp, "model_dump", None)
    if callable(dump):
        return dump()
    raise TypeError("cannot read a response of type %s" % type(resp).__name__)


def parse_response(body, count, counts):
    """Turn one response body into a list of program dicts; update `counts`.

    Always check stop_reason before reading content: a refusal has no text, and
    a max_tokens reply is cut off in the middle of the JSON.
    """
    stop = body.get("stop_reason")
    if stop == "refusal":
        d = body.get("stop_details") or {}
        counts.refusals += 1
        log.warning("model refused this call (category=%s): %s",
                    d.get("category"), one_line(d.get("explanation") or ""))
        return []
    if stop == "max_tokens":
        counts.truncated += 1
        log.warning("model reply was cut off at the token limit; no programs kept")
        return []
    if stop not in ("end_turn", "stop_sequence"):
        counts.invalid += 1
        log.warning("unexpected stop_reason %r; no programs kept", stop)
        return []
    text = next((b.get("text") for b in body.get("content") or []
                 if b.get("type") == "text"), None)
    try:
        doc = json.loads(text)
        raw = doc["programs"]
        progs = []
        for p in raw:
            if not all(isinstance(p.get(k), str) for k in PROGRAM_KEYS):
                raise ValueError("a program is missing a key")
            progs.append({k: p[k] for k in PROGRAM_KEYS})
    except (TypeError, KeyError, ValueError, AttributeError) as e:
        counts.invalid += 1
        log.warning("model reply is not the expected JSON (%s); no programs kept", e)
        return []
    if len(progs) > count:
        counts.extra_dropped += len(progs) - count
        progs = progs[:count]
    return progs


class RedteamClient:
    def __init__(self, live=False, model=DEFAULT_MODEL, environ=None,
                 sdk_factory=None, fixture_dir=None, template_path=None):
        """`live` is the --live flag. With it set, the API key must be in the
        environment, or this raises LiveModeError right here, before any work.
        `sdk_factory` (tests) returns the SDK client object instead of importing
        the real package."""
        env = os.environ if environ is None else environ
        self.live = bool(live)
        self.model = model
        self._sdk_factory = sdk_factory
        self.fixture_dir = Path(fixture_dir) if fixture_dir else FIXTURE_DIR
        self.template = promptmod.load_template(template_path)
        if self.live and not env.get("ANTHROPIC_API_KEY"):
            raise LiveModeError("live mode needs the ANTHROPIC_API_KEY environment "
                                "variable. Set it, or leave out --live to replay the "
                                "recorded fixtures.")

    # --- request ----------------------------------------------------------

    def build_request(self, prompt_text):
        return {
            "model": self.model,
            "max_tokens": MAX_TOKENS,
            "system": promptmod.SYSTEM_PROMPT,
            "messages": [{"role": "user", "content": prompt_text}],
            "thinking": {"type": "adaptive"},
            "output_config": {
                "effort": EFFORT,
                "format": {"type": "json_schema", "schema": response_schema()},
            },
            "betas": [FALLBACK_BETA],
            "fallbacks": "default",
        }

    # --- generate ---------------------------------------------------------

    def generate(self, history=None, count=promptmod.DEFAULT_COUNT, calls=1,
                 fixtures=None, j0_ns=None):
        """One batch of programs: `calls` live calls, or a fixture replay."""
        prompt_text = promptmod.render(self.template.text, history, count, j0_ns)
        res = BatchResult(mode="live" if self.live else "fixture", model=self.model,
                          prompt_file=self.template.name,
                          prompt_sha256=self.template.sha256, requested=count)
        if self.live:
            self._generate_live(res, prompt_text, count, calls)
        else:
            self._replay(res, count, fixtures)
        return res

    def generate_live(self, *args, **kw):
        if not self.live:
            raise LiveModeError("this client is in fixture mode; pass --live (and set "
                                "ANTHROPIC_API_KEY) to call the model")
        return self.generate(*args, **kw)

    def _generate_live(self, res, prompt_text, count, calls):
        sdk = self._sdk()
        req = self.build_request(prompt_text)
        for _ in range(max(1, int(calls))):
            body = _as_dict(sdk.beta.messages.create(**req))
            res.counts.calls += 1
            res.programs += parse_response(body, count, res.counts)
            for k, v in (body.get("usage") or {}).items():
                if isinstance(v, int):
                    res.usage[k] = res.usage.get(k, 0) + v

    def _sdk(self):
        if self._sdk_factory is not None:
            return self._sdk_factory()
        try:
            import anthropic    # live path only: the tests never need the package
        except ImportError as e:
            raise LiveModeError("live mode needs the anthropic package: "
                                "pip install -r requirements.txt") from e
        return anthropic.Anthropic()

    def _replay(self, res, count, fixtures):
        for f in self._fixture_files(fixtures):
            body = json.loads(f.read_text(encoding="utf-8"))
            res.counts.calls += 1
            res.replayed.append(f.name)
            res.programs += parse_response(_as_dict(body), count, res.counts)

    def _fixture_files(self, names):
        if not names:
            files = sorted(self.fixture_dir.glob("*.json"))
            if not files:
                raise FileNotFoundError("no recorded responses in %s" % self.fixture_dir)
            return files
        out = []
        for n in names:
            for cand in (Path(n), self.fixture_dir / n, self.fixture_dir / (n + ".json")):
                if cand.is_file():
                    out.append(cand)
                    break
            else:
                raise FileNotFoundError("no recorded response called %r in %s"
                                        % (n, self.fixture_dir))
        return out
