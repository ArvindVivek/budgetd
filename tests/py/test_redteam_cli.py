"""The command line: help text, and a whole round with the fake tools."""
import contextlib
import io
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import rt_support
from host.redteam import __main__ as cli


def run(argv, env=None):
    out, err = io.StringIO(), io.StringIO()
    with mock.patch.dict(os.environ, env or {}, clear=False):
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            try:
                rc = cli.main(argv)
            except SystemExit as e:
                rc = e.code
    return rc, out.getvalue(), err.getvalue()


class HelpTest(unittest.TestCase):
    def test_top_level_help_is_plain_english(self):
        rc, out, _ = run(["--help"])
        self.assertEqual(rc, 0)
        for word in ("generate", "random", "prescreen", "ingest", "compare",
                     "Typical round", "regression programs"):
            self.assertIn(word, out)

    def test_each_command_has_help(self):
        for cmd in ("generate", "random", "prescreen", "ingest", "compare"):
            rc, out, _ = run([cmd, "--help"])
            self.assertEqual(rc, 0, cmd)
            self.assertIn("usage:", out)
        rc, out, _ = run(["generate", "--help"])
        self.assertIn("--live", out)
        self.assertIn("ANTHROPIC_API_KEY", out)
        self.assertIn("claude-opus-5-5", out)


class RoundTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.d = Path(self._tmp.name)
        self.env = {"BUDGETD_HOGCHECK": str(rt_support.FAKE_HOGCHECK),
                    "BUDGETD_SIMRUN": str(rt_support.FAKE_SIMRUN)}

    def test_generate_random_prescreen_compare(self):
        d = self.d
        with self.assertLogs("budgetd.redteam", level="WARNING"):
            rc, out, _ = run(["generate", "--out", str(d / "m")], self.env)
        self.assertEqual(rc, 0)
        self.assertIn("Wrote 10 programs", out)
        self.assertIn("fixture mode, 3 calls", out)
        self.assertIn("Refused: 1. Cut off by the length limit: 1.", out)
        self.assertIn("redteam_v1.md", out)

        rc, out, _ = run(["random", "--out", str(d / "r"), "--seed", "3", "--like", str(d / "m")])
        self.assertEqual(rc, 0)
        self.assertIn("Wrote 10 random programs (seed 3)", out)

        rc, out, _ = run(["prescreen", str(d / "m"), str(d / "r"), "--out", str(d / "p")], self.env)
        self.assertEqual(rc, 0)
        self.assertIn("Queued for the VM", out)
        self.assertIn("queued for the VM:", out)
        doc = json.loads((d / "p" / "prescreen.json").read_text())
        self.assertEqual(sorted(doc["sources"]), ["model", "random"])

        rc, out2, _ = run(["compare", str(d / "p" / "prescreen.json")])
        self.assertEqual(rc, 0)
        self.assertIn("Programs generated", out2)
        rc, out3, _ = run(["compare", str(d / "p" / "prescreen.json"), "--json"])
        self.assertEqual(json.loads(out3)["model"]["generated"], 10)

    def test_ingest_dry_run(self):
        csv = self.d / "redteam.csv"
        csv.write_text("id,file,releases,misses,max_delay_ns,rule_ns,breach\n")
        rc, out, _ = run(["ingest", str(csv), "--attacks-dir", str(self.d / "a"), "--dry-run"])
        self.assertEqual(rc, 0)
        self.assertIn("No confirmed breaks", out)

    def test_live_without_a_key_is_a_clear_error_not_a_traceback(self):
        env = dict(self.env)
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop("ANTHROPIC_API_KEY", None)
            rc, out, err = run(["generate", "--out", str(self.d / "m"), "--live"], env)
        self.assertEqual(rc, 2)
        self.assertIn("ANTHROPIC_API_KEY", err)
        self.assertFalse((self.d / "m").exists())

    def test_missing_tool_is_a_clear_error(self):
        with tempfile.TemporaryDirectory() as empty:
            env = {"BUDGETD_BUILD": empty, "BUDGETD_HOGCHECK": "", "BUDGETD_SIMRUN": ""}
            with mock.patch.dict(os.environ, env):
                run(["generate", "--out", str(self.d / "m"), "--fixture", "01_ok.json"])
                rc, _, err = run(["prescreen", str(self.d / "m"), "--out", str(self.d / "p")])
        self.assertEqual(rc, 2)
        self.assertIn("make tools", err)


if __name__ == "__main__":
    unittest.main()
