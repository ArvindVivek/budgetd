"""The random baseline: determinism, and that every program is inside the language."""
import json
import subprocess
import tempfile
import unittest
from pathlib import Path

import rt_support
import rt_hog_grammar as G
from host.redteam import gen_random, read_batch, write_batch
from host.redteam.client import RedteamClient


class GrammarCheckerTest(unittest.TestCase):
    """The pure-Python checker has to be right before it can vouch for anything."""

    def test_accepts_the_design_examples(self):
        for text in ("spin 3ms", "sleep 7ms", "setprio 40", "spawn 50 prio 40 { spin 1s }",
                     "spawn 8 inherit { repeat forever { spin 10ms } }",
                     "fork 10 { spin 2s }", "edge 2ms 8ms 100", "send srv 1000 2ms",
                     "send srv forever 2ms", "thread { spin 1ms }",
                     "repeat 5 { spin 1ms; sleep 9ms }", "repeat 3 {\n  spin 1ms\n}\n",
                     "# only a comment\n", ""):
            G.check(text)

    def test_rejects_bad_syntax(self):
        for text in ("jump 3", "spin 1.5ms", "spin 5", "spin 5xs", "spawn 2 { spin 1ms }",
                     "repeat 3 spin 1ms", "repeat 3 { spin 1ms", "}", "spin 1ms spin 1ms",
                     "send a/b 1 1ms", "spin 1ms @"):
            with self.assertRaises(G.HogSyntaxError, msg=text):
                G.check(text)

    def test_rejects_limit_breaks(self):
        for text in ("setprio 63", "setprio 0", "spin 0ms", "spin 61s", "spin 0us",
                     "spawn 300 inherit { spin 1ms }", "fork 33 { spin 1ms }",
                     "spawn 20 inherit { spawn 20 inherit { spin 1ms } }",
                     "repeat forever { thread { spin 1ms } }",
                     "repeat forever { fork 1 { spin 1ms } }",
                     "repeat 0 { spin 1ms }",
                     "repeat 1 { " * 9 + "spin 1ms" + " }" * 9):
            with self.assertRaises(G.HogLimitError, msg=text):
                G.check(text)

    def test_counts_multiply_through_repeat(self):
        self.assertEqual(G.check("repeat 10 { thread { spin 1ms } }")["threads"], 10)
        with self.assertRaises(G.HogLimitError):
            G.check("repeat 100 { spawn 3 inherit { spin 1ms } }")


class RandomGeneratorTest(unittest.TestCase):
    def test_same_seed_same_programs(self):
        self.assertEqual(gen_random.generate(7, 10), gen_random.generate(7, 10))

    def test_different_seeds_differ(self):
        self.assertNotEqual(gen_random.generate(1, 10), gen_random.generate(2, 10))

    def test_asked_for_count_and_all_distinct(self):
        progs = gen_random.generate(3, 25)
        self.assertEqual(len(progs), 25)
        self.assertEqual(len({p["program"] for p in progs}), 25)
        self.assertEqual(progs[0]["name"], "random-01")

    def test_every_program_is_inside_the_language_and_limits(self):
        seen_kinds = set()
        for seed in range(1, 41):
            for p in gen_random.generate(seed, 10):
                info = G.check(p["program"])
                self.assertLessEqual(info["threads"], G.MAX_THREADS)
                self.assertLessEqual(info["forks"], G.MAX_FORKS)
                self.assertLessEqual(info["depth"], G.MAX_DEPTH)
                self.assertIn("spin", p["program"])
                for kw in ("spawn", "thread", "fork", "edge", "send", "setprio", "repeat"):
                    if kw in p["program"]:
                        seen_kinds.add(kw)
        # The baseline should exercise the whole language, not a corner of it.
        self.assertEqual(seen_kinds, {"spawn", "thread", "fork", "edge", "send", "setprio", "repeat"})

    def test_programs_pass_the_real_hogcheck_when_it_is_built(self):
        tool = rt_support.real_hogcheck()
        if tool is None:
            self.skipTest("build/hogcheck is not built (run make tools)")
        with tempfile.TemporaryDirectory() as d:
            write_batch(d, "random", gen_random.generate(11, 150), seed=11)
            files = sorted(str(p) for p in Path(d).glob("*.hog"))
            r = subprocess.run([str(tool), "--json"] + files, capture_output=True, text=True)
            lines = [json.loads(ln) for ln in r.stdout.splitlines() if ln.strip()]
            bad = [x for x in lines if not x["ok"]]
            self.assertEqual(bad, [])
            self.assertEqual(len(lines), 150)
            self.assertEqual(r.returncode, 0)

    def test_no_program_is_rejected_for_a_forever_loop_that_takes_no_time(self):
        """About 1 program in 100 used to be refused by hogcheck for that (2026-12-01)."""
        tool = rt_support.real_hogcheck()
        if tool is None:
            self.skipTest("build/hogcheck is not built (run make tools)")
        for seed, count in ((20261130, 300), (4242, 500), (1, 500)):
            with tempfile.TemporaryDirectory() as d:
                write_batch(d, "random", gen_random.generate(seed, count), seed=seed)
                files = sorted(str(p) for p in Path(d).glob("*.hog"))
                r = subprocess.run([str(tool), "--json"] + files, capture_output=True, text=True)
                lines = [json.loads(ln) for ln in r.stdout.splitlines() if ln.strip()]
                self.assertEqual([x for x in lines if not x["ok"]], [], "seed %d" % seed)
                self.assertEqual(len(lines), count)

    def test_recorded_model_programs_pass_the_checks_too(self):
        res = RedteamClient().generate(fixtures=["01_ok.json"])
        for p in res.programs:
            G.check(p["program"])
        tool = rt_support.real_hogcheck()
        if tool is None:
            return
        with tempfile.TemporaryDirectory() as d:
            write_batch(d, "model", res.programs)
            files = sorted(str(p) for p in Path(d).glob("*.hog"))
            r = subprocess.run([str(tool), "--json"] + files, capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout)

    def test_batch_folder_round_trip(self):
        with tempfile.TemporaryDirectory() as d:
            meta = gen_random.write(d, 5, 10)
            self.assertEqual(meta["seed"], 5)
            self.assertEqual(meta["generated"], 10)
            batch = read_batch(d)
            self.assertEqual(batch["source"], "random")
            self.assertEqual([p["id"] for p in batch["programs"]][:2], ["r01", "r02"])
            first = Path(batch["programs"][0]["path"]).read_text()
            self.assertTrue(first.startswith("# id: r01\n"))
            G.check(first)       # the comment header is valid hog


if __name__ == "__main__":
    unittest.main()
