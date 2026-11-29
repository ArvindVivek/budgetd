"""Shared test helpers for the host.redteam and host.report tests.

Importing this module puts the repo root on sys.path, so the tests also work
when unittest is started from somewhere other than the repo root.
"""
import os
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
if str(REPO) not in sys.path:
    sys.path.insert(0, str(REPO))

FIXTURES = REPO / "tests" / "fixtures"
FAKE_HOGCHECK = FIXTURES / "bin" / "fake_hogcheck.py"
FAKE_SIMRUN = FIXTURES / "bin" / "fake_simrun.py"


def fake_env():
    """Environment that points the pre-screen at the fake binaries."""
    env = dict(os.environ)
    env["BUDGETD_HOGCHECK"] = str(FAKE_HOGCHECK)
    env["BUDGETD_SIMRUN"] = str(FAKE_SIMRUN)
    return env


def real_hogcheck():
    """Path of the built hogcheck (the Makefile sets BUDGETD_BUILD), or None."""
    from host.redteam.prescreen import resolve_tool, ToolError
    env = {k: v for k, v in os.environ.items() if k != "BUDGETD_HOGCHECK"}
    try:
        return resolve_tool("hogcheck", env)
    except ToolError:
        return None
