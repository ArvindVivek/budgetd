"""Pre-screen: the queue rule and the model-versus-random table, using the fake tools."""
import contextlib
import json
import logging
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import rt_support
from host.redteam import compare as compare_mod
from host.redteam import gen_random, prescreen, write_batch
from host.redteam.client import RedteamClient

B = 7_200_000
ESCAPE_RULE = 13_700_000


@contextlib.contextmanager
def _quiet_logs():
    """The refusal and cut-off fixtures log warnings on purpose; keep test output clean."""
    logging.disable(logging.WARNING)
    try:
        yield
    finally:
        logging.disable(logging.NOTSET)


def sim_prog(name, body="spin 1ms", delay=None, misses=0, rule=None):
    """A program whose fake simulator answer is set by a `# fake-sim:` comment."""
    text = body
    if delay is not None:
        text = "# fake-sim: delay_ns=%d misses=%d%s\n%s" % (
            delay, misses, " rule_ns=%d" % rule if rule else "", body)
    return {"name": name, "idea": "test", "leak": "L1", "program": text}


class QueueRuleTest(unittest.TestCase):
    def screen(self, programs, source="model", **meta):
        with tempfile.TemporaryDirectory() as d:
            batch, out = Path(d) / "batch", Path(d) / "out"
            write_batch(batch, source, programs, **meta)
            doc = prescreen.prescreen([batch], out, environ=rt_support.fake_env())
            queue_files = sorted(p.name for p in (out / "queue").glob("*.hog"))
            queue_txt = (out / "queue" / "queue.txt").read_text()
            saved = json.loads((out / "prescreen.json").read_text())
        return doc, queue_files, queue_txt, saved

    def by_name(self, doc):
        return {p["name"]: p for p in doc["programs"]}

    def test_exactly_80_percent_is_not_queued_just_above_is(self):
        doc, files, _, _ = self.screen([
            sim_prog("at-80", delay=5_760_000),
            sim_prog("above-80", delay=5_760_001),
            sim_prog("quiet", delay=1_000_000)])
        p = self.by_name(doc)
        self.assertFalse(p["at-80"]["queued"])
        self.assertTrue(p["above-80"]["queued"])
        self.assertEqual(p["above-80"]["reason"], "delay above 80% of the rule")
        self.assertFalse(p["quiet"]["queued"])
        self.assertEqual(files, ["m02.hog"])

    def test_a_simulator_breach_is_queued_even_with_a_small_delay(self):
        doc, files, _, _ = self.screen([sim_prog("misses", delay=500_000, misses=1)])
        p = doc["programs"][0]
        self.assertTrue(p["sim"]["breach"])
        self.assertTrue(p["queued"])
        self.assertEqual(p["reason"], "simulator breach")
        self.assertEqual(doc["sources"]["model"]["sim_breaches"], 1)

    def test_a_delay_over_the_rule_is_a_breach_and_queued(self):
        doc, _, _, _ = self.screen([sim_prog("late", delay=B + 1)])
        self.assertTrue(doc["programs"][0]["sim"]["breach"])
        self.assertTrue(doc["programs"][0]["queued"])

    def test_escape_programs_are_judged_against_the_escape_rule(self):
        # 9 ms is over B but under 80% of 13.7 ms (10.96 ms): fine for an escape program.
        doc, _, _, _ = self.screen([
            sim_prog("escape-ok", body="setprio 40\nspin 1ms", delay=9_000_000),
            sim_prog("plain-late", body="spin 1ms", delay=9_000_000)])
        p = self.by_name(doc)
        self.assertEqual(p["escape-ok"]["sim"]["rule_ns"], ESCAPE_RULE)
        self.assertFalse(p["escape-ok"]["queued"])
        self.assertTrue(p["plain-late"]["queued"])

    def test_rejected_and_failed_programs_never_reach_the_queue(self):
        doc, files, _, _ = self.screen([
            sim_prog("bad-syntax", body="BADSYNTAX"),
            sim_prog("too-big", body="TOOMANY"),
            sim_prog("sim-crash", body="SIMFAIL"),
            sim_prog("fine", delay=6_000_000)])
        p = self.by_name(doc)
        self.assertEqual(p["bad-syntax"]["status"], "syntax_error")
        self.assertEqual(p["too-big"]["status"], "over_limit")
        self.assertEqual(p["sim-crash"]["status"], "sim_error")
        self.assertIn("cannot run", p["sim-crash"]["error"])
        self.assertEqual(files, ["m04.hog"])
        s = doc["sources"]["model"]
        self.assertEqual((s["generated"], s["parsed"], s["within_limits"], s["simulated"],
                          s["queued"], s["sim_breaches"]), (4, 3, 2, 1, 1, 0))

    def test_queue_folder_matches_the_queued_ids(self):
        doc, files, txt, saved = self.screen([
            sim_prog("a", delay=6_000_000), sim_prog("b", delay=1_000_000),
            sim_prog("c", delay=7_000_000)])
        self.assertEqual(doc["queue"], ["m01", "m03"])
        self.assertEqual(files, ["m01.hog", "m03.hog"])
        self.assertEqual(txt, "m01.hog\nm03.hog\n")
        self.assertEqual(saved["queue"], ["m01", "m03"])

    def test_simulator_arguments_are_passed(self):
        with mock.patch.object(prescreen, "_run") as run:
            run.return_value = mock.Mock(
                returncode=0, stderr="",
                stdout=json.dumps({"max_delay_ns": 1, "rule_ns": B, "breach": False}) + "\n")
            sim, err = prescreen.simulate(Path("simrun"), "x.hog", 12, 7)
        self.assertEqual(run.call_args[0][1], ["--hog", "x.hog", "--seconds", "12", "--seed", "7"])
        self.assertIsNone(err)
        self.assertEqual(sim["rule_ns"], B)


class ToolResolutionTest(unittest.TestCase):
    def test_overrides_win_over_the_build_folder(self):
        env = {"BUDGETD_HOGCHECK": str(rt_support.FAKE_HOGCHECK), "BUDGETD_BUILD": "/nonexistent"}
        self.assertEqual(prescreen.resolve_tool("hogcheck", env), rt_support.FAKE_HOGCHECK)

    def test_build_folder_is_used_without_an_override(self):
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / "simrun").write_text("")
            self.assertEqual(prescreen.resolve_tool("simrun", {"BUDGETD_BUILD": d}),
                             Path(d) / "simrun")

    def test_missing_tool_says_how_to_build_it(self):
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaises(prescreen.ToolError) as cm:
                prescreen.resolve_tool("hogcheck", {"BUDGETD_BUILD": d})
        self.assertIn("make tools", str(cm.exception))
        self.assertIn("BUDGETD_HOGCHECK", str(cm.exception))

    def test_real_environment_variables_are_honored(self):
        with mock.patch.dict(os.environ, {"BUDGETD_SIMRUN": str(rt_support.FAKE_SIMRUN)}):
            self.assertEqual(prescreen.resolve_tool("simrun"), rt_support.FAKE_SIMRUN)


class ComparisonTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # One pre-screen of 20 programs (40 fake-tool processes) shared by all tests here.
        cls._tmp = tempfile.TemporaryDirectory()
        cls.d = Path(cls._tmp.name)
        with _quiet_logs():
            model = RedteamClient().generate(fixtures=["01_ok.json", "02_refusal.json",
                                                       "03_max_tokens.json"])
        write_batch(cls.d / "model", "model", model.programs, **dict(model.meta()))
        gen_random.write(cls.d / "random", 4, len(model.programs))
        cls.doc = prescreen.prescreen([cls.d / "model", cls.d / "random"], cls.d / "out",
                                      environ=rt_support.fake_env())

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def test_funnel_counts_for_both_sources(self):
        doc = self.doc
        m, r = doc["sources"]["model"], doc["sources"]["random"]
        self.assertEqual((m["generated"], r["generated"]), (10, 10))
        for s in (m, r):
            self.assertEqual((s["parsed"], s["within_limits"], s["simulated"]), (10, 10, 10))
        # The queue rule applied to the recorded simulator answers, independently.
        for src, s in (("model", m), ("random", r)):
            mine = [p for p in doc["programs"] if p["source"] == src]
            want = sum(1 for p in mine
                       if p["sim"]["breach"] or p["sim"]["max_delay_ns"] * 10 > p["sim"]["rule_ns"] * 8)
            self.assertEqual(s["queued"], want)
            self.assertEqual(s["sim_breaches"], sum(1 for p in mine if p["sim"]["breach"]))
        self.assertGreater(m["queued"], 0)
        self.assertLess(m["queued"], 10)          # the fake spreads delays across the threshold
        self.assertEqual((m["refusals"], m["truncated"]), (1, 1))
        self.assertEqual(m["prompt_file"], "redteam_v1.md")
        self.assertEqual(r["seed"], 4)

    def test_table_has_a_row_per_step_and_a_column_per_source(self):
        doc = self.doc
        table = compare_mod.format_table(doc["sources"])
        lines = table.splitlines()
        self.assertEqual(lines[0].split(), ["Step", "Model", "Random"])
        text = "\n".join(lines)
        for label in ("Programs generated", "Parsed (no syntax error)",
                      "Within the safety limits", "Simulated", "Queued for the VM",
                      "Broke the bound in the simulator", "Model refusals"):
            self.assertIn(label, text)
        row = {ln[:34].strip(): ln[34:].split() for ln in lines[2:]}
        self.assertEqual(row["Programs generated"], ["10", "10"])
        self.assertEqual(row["Model refusals"], ["1", "-"])      # random has no refusals
        self.assertEqual(row["Queued for the VM"],
                         [str(doc["sources"]["model"]["queued"]), str(doc["sources"]["random"]["queued"])])

    def test_vm_rows_count_confirmed_breaks_per_source(self):
        doc = self.doc
        ids = doc["queue"]
        with tempfile.TemporaryDirectory() as d:
            csv_path = Path(d) / "redteam.csv"
            rows = ["id,file,releases,misses,max_delay_ns,rule_ns,breach"]
            for n, pid in enumerate(ids):
                rows.append("%s,%s.hog,1000,0,8000000,7200000,%d" % (pid, pid, 1 if n == 0 else 0))
            csv_path.write_text("\n".join(rows) + "\n")
            sources, table = compare_mod.compare(self.d / "out" / "prescreen.json", csv_path)
        first_src = next(p["source"] for p in doc["programs"] if p["id"] == ids[0])
        other = "random" if first_src == "model" else "model"
        self.assertEqual(sources[first_src]["vm_confirmed"], 1)
        self.assertEqual(sources[other]["vm_confirmed"], 0)
        self.assertEqual(sources["model"]["vm_run"] + sources["random"]["vm_run"], len(ids))
        self.assertIn("Confirmed on the VM", table)

    def test_vm_csv_with_the_wrong_header_is_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "x.csv"
            p.write_text("id,file\nm01,x\n")
            with self.assertRaises(ValueError):
                compare_mod.read_vm_csv(p)


if __name__ == "__main__":
    unittest.main()
