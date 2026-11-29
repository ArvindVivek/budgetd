"""Ingest: confirmed VM breaks become tests/attacks/NNN-name.hog (always in a temp dir here)."""
import tempfile
import unittest
from pathlib import Path

import rt_support
from host.redteam import gen_random, ingest, prescreen, write_batch
from host.redteam.prompt import load_template

HEADER = "id,file,releases,misses,max_delay_ns,rule_ns,breach"


class IngestTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # One model and one random program, both queued, so ids and sources are real.
        cls._tmp = tempfile.TemporaryDirectory()
        cls.d = Path(cls._tmp.name)
        model = [{"name": "Window edge train", "idea": "x", "leak": "L3",
                  "program": "# fake-sim: delay_ns=6000000 misses=0\nedge 2ms 8ms 100"}]
        tpl = load_template()
        write_batch(cls.d / "model", "model", model, prompt_file=tpl.name,
                    prompt_sha256=tpl.sha256, refusals=0, truncated=0)
        write_batch(cls.d / "random", "random",
                    [{"name": "random-01", "idea": "r", "leak": "random",
                      "program": "# fake-sim: delay_ns=6500000 misses=0\nspin 3ms"}],
                    seed=9, refusals=0, truncated=0)
        prescreen.prescreen([cls.d / "model", cls.d / "random"], cls.d / "out",
                            environ=rt_support.fake_env())
        cls.pre = cls.d / "out" / "prescreen.json"
        cls.queue = cls.d / "out" / "queue"

    @classmethod
    def tearDownClass(cls):
        cls._tmp.cleanup()

    def setUp(self):
        self._attacks_tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._attacks_tmp.cleanup)
        self.attacks = Path(self._attacks_tmp.name) / "attacks"
        self.attacks.mkdir()

    def csv(self, *rows):
        p = self.d / "redteam.csv"
        p.write_text("\n".join([HEADER] + list(rows)) + "\n")
        return p

    def run_ingest(self, rows, **kw):
        kw.setdefault("date", "2026-12-02")
        return ingest.ingest(self.csv(*rows), attacks_dir=self.attacks,
                             prescreen_path=self.pre, queue_dir=self.queue, **kw)

    def test_saves_only_confirmed_breaks_with_the_next_number(self):
        (self.attacks / "002-old.hog").write_text("spin 1ms\n")
        res = self.run_ingest(["m01,m01.hog,1000,3,9100000,7200000,1",
                               "r01,r01.hog,1000,0,5000000,7200000,0"])
        self.assertEqual([(r["id"], r["status"]) for r in res], [("m01", "saved")])
        saved = sorted(p.name for p in self.attacks.glob("*.hog"))
        self.assertEqual(saved, ["002-old.hog", "003-window-edge-train.hog"])

    def test_numbering_starts_at_001_in_an_empty_folder(self):
        res = self.run_ingest(["m01,m01.hog,1000,1,8000000,7200000,1"])
        self.assertTrue(res[0]["path"].endswith("001-window-edge-train.hog"))

    def test_two_breaks_get_consecutive_numbers(self):
        res = self.run_ingest(["m01,m01.hog,1000,1,8000000,7200000,1",
                               "r01,r01.hog,1000,2,8100000,7200000,true"])
        names = [Path(r["path"]).name for r in res]
        self.assertEqual(names, ["001-window-edge-train.hog", "002-random-01.hog"])

    def test_header_says_what_it_found_when_and_where_from(self):
        res = self.run_ingest(["m01,m01.hog,1000,3,9100000,7200000,1"])
        lines = Path(res[0]["path"]).read_text().splitlines()
        self.assertTrue(lines[0].startswith("# Found by the stress-test loop"))
        self.assertEqual(lines[1], "# what it found: 3 missed deadlines in 1000 releases; "
                                   "largest wakeup delay 9.1 ms against a rule of 7.2 ms "
                                   "(126% of the rule)")
        self.assertEqual(lines[2], "# date: 2026-12-02")
        self.assertEqual(lines[3], "# source: model (prompt redteam_v1.md, sha256 %s)"
                         % load_template().sha256)
        self.assertEqual(lines[4], "# fixed by: pending")
        self.assertIn("edge 2ms 8ms 100", lines)

    def test_random_source_names_the_seed(self):
        res = self.run_ingest(["r01,r01.hog,1000,2,8100000,7200000,1"])
        text = Path(res[0]["path"]).read_text()
        self.assertIn("# source: random generator (seed 9)", text)

    def test_saved_file_is_still_a_valid_program(self):
        import rt_hog_grammar as G
        res = self.run_ingest(["m01,m01.hog,1000,3,9100000,7200000,1"])
        G.check(Path(res[0]["path"]).read_text())

    def test_running_it_twice_does_not_save_duplicates(self):
        rows = ["m01,m01.hog,1000,3,9100000,7200000,1"]
        self.run_ingest(rows)
        res = self.run_ingest(rows)
        self.assertEqual(res[0]["status"], "duplicate")
        self.assertEqual(len(list(self.attacks.glob("*.hog"))), 1)

    def test_dry_run_writes_nothing(self):
        res = self.run_ingest(["m01,m01.hog,1000,3,9100000,7200000,1"], dry_run=True)
        self.assertEqual(res[0]["status"], "saved")
        self.assertEqual(list(self.attacks.glob("*.hog")), [])

    def test_works_without_a_prescreen_file(self):
        csv = self.csv("m01,m01.hog,1000,1,8000000,7200000,1")
        res = ingest.ingest(csv, attacks_dir=self.attacks, queue_dir=self.queue,
                            date="2026-12-02")
        self.assertTrue(res[0]["path"].endswith("001-m01.hog"))     # name from the file stem
        self.assertIn("# source: model (prompt unknown", Path(res[0]["path"]).read_text())

    def test_missing_program_is_an_error(self):
        with self.assertRaises(ingest.IngestError):
            self.run_ingest(["m77,m77.hog,1000,1,8000000,7200000,1"])

    def test_wrong_csv_header_is_an_error(self):
        p = self.d / "bad.csv"
        p.write_text("id,file\nm01,m01.hog\n")
        with self.assertRaises(ValueError):
            ingest.ingest(p, attacks_dir=self.attacks)

    def test_nothing_is_written_to_the_real_attacks_folder(self):
        real = rt_support.REPO / "tests" / "attacks"
        before = sorted(p.name for p in real.glob("*")) if real.is_dir() else None
        self.run_ingest(["m01,m01.hog,1000,3,9100000,7200000,1"])
        after = sorted(p.name for p in real.glob("*")) if real.is_dir() else None
        self.assertEqual(before, after)

    def test_normalized_body_ignores_comments_and_spacing(self):
        a = "# c\nspin   1ms  # trailing\n\nsleep 2ms\n"
        b = "spin 1ms\nsleep 2ms"
        self.assertEqual(ingest.normalized_body(a), ingest.normalized_body(b))


if __name__ == "__main__":
    unittest.main()
