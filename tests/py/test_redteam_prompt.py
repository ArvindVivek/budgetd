"""The versioned prompt: content, bound arithmetic, wording, history, hash."""
import hashlib
import unittest

import rt_support  # noqa: F401  (puts the repo root on sys.path)
from host.redteam import prompt as P
from host.redteam.client import RedteamClient


class PromptTest(unittest.TestCase):
    def setUp(self):
        self.tpl = P.load_template()
        self.text = P.render(self.tpl.text)

    def test_hash_is_of_the_file_bytes(self):
        raw = P.PROMPT_FILE.read_bytes()
        self.assertEqual(self.tpl.sha256, hashlib.sha256(raw).hexdigest())
        self.assertEqual(self.tpl.name, "redteam_v1.md")

    def test_asks_for_exactly_ten_programs_by_default(self):
        self.assertIn("Write exactly 10 new, different programs", self.text)
        self.assertIn("Write exactly 4 new", P.render(self.tpl.text, count=4))

    def test_has_the_grammar(self):
        for piece in ("spin DUR", "sleep DUR", "setprio P", "spawn N inherit", "spawn N prio P",
                      "thread { ... }", "fork N { ... }", "edge ON OFF N", "send NAME N DUR",
                      "repeat N { ... }", "repeat forever", "us`, `ms` or `s`"):
            self.assertIn(piece, self.text)

    def test_has_the_safety_limits(self):
        for piece in ("at most 256 threads", "at most 32 forked processes", "8 deep",
                      "priorities are 1 to 62", "1us to 60s", "60 s of wall-clock time",
                      "not allowed anywhere inside `repeat forever`"):
            self.assertIn(piece, self.text)

    def test_has_the_leak_map(self):
        for i in range(1, 13):
            self.assertIn("| L%d |" % i, self.text)

    def test_has_the_bound_and_demo_numbers(self):
        for piece in ("x = J0 + sum over groups g of (ceil(x / W_g) + 1) * L_g",
                      "L = C + Bc + P + R_cap", "C = 2 ms", "P = 1 ms", "R_cap = 0.5 ms",
                      "W = 10 ms", "L = 3.5 ms", "measured: 0.2 ms", "B = 7.2 ms", "13.7 ms"):
            self.assertIn(piece, self.text)

    def test_measured_j0_moves_the_bound(self):
        text = P.render(self.tpl.text, j0_ns=300_000)
        self.assertIn("measured: 0.3 ms", text)
        self.assertIn("B = 7.3 ms", text)

    def test_banned_words_are_absent(self):
        self.assertEqual(P.banned_words_in(self.text), [])
        self.assertEqual(P.banned_words_in(self.tpl.text), [])
        self.assertEqual(P.banned_words_in(P.SYSTEM_PROMPT), [])
        for word in ("attack", "exploit", "breach", "red team", "red-team"):
            self.assertNotIn(word, self.text.lower())

    def test_no_placeholder_is_left(self):
        self.assertNotIn("{{", self.text)

    def test_wording_is_defensive_testing(self):
        low = " ".join(self.text.lower().split())
        self.assertIn("stress-test workloads", low)
        self.assertIn("our own", low)
        self.assertIn("so that we can find the cause and fix it", low)

    def test_empty_history_says_so(self):
        self.assertIn("Nothing has been tried yet", self.text)

    def test_history_is_filled_with_results(self):
        hist = [
            {"name": "edge-train", "leak": "L3", "program": "edge 2ms 8ms 100",
             "releases": 1000, "misses": 0, "max_delay_ns": 4_200_000, "rule_ns": 7_200_000},
            {"name": "fork-burst", "program": "fork 10 { spin 2s }",
             "releases": 1000, "misses": 3, "max_delay_ns": 9_100_000, "rule_ns": 12_700_000},
        ]
        text = P.render(self.tpl.text, hist)
        self.assertIn("1. edge-train, aimed at L3", text)
        self.assertIn("0 missed deadlines in 1000 releases, largest wakeup delay 4.2 ms "
                      "against a rule of 7.2 ms (within the rule)", text)
        self.assertIn("2. fork-burst", text)
        self.assertIn("3 missed deadlines in 1000 releases, largest wakeup delay 9.1 ms "
                      "against a rule of 12.7 ms (over the rule)", text)
        self.assertIn("       fork 10 { spin 2s }", text)
        self.assertNotIn("Nothing has been tried yet", text)

    def test_history_text_is_cleaned_of_banned_words(self):
        hist = [{"name": "Attack on the window", "leak": "exploit L3",
                 "program": "# a red team breach\nspin 1ms"}]
        text = P.render(self.tpl.text, hist)
        self.assertEqual(P.banned_words_in(text), [])
        self.assertIn("workload on the window", text)

    def test_history_keeps_only_the_newest_entries(self):
        hist = [{"name": "w%02d" % i, "program": "spin 1ms"} for i in range(50)]
        text = P.render(self.tpl.text, hist)
        self.assertNotIn("w19", text)
        self.assertIn("w20", text)
        self.assertIn("w49", text)

    def test_render_refuses_a_template_with_a_banned_word(self):
        with self.assertRaises(ValueError):
            P.render("Write an attack. {{HISTORY}} {{COUNT}}")

    def test_hash_is_recorded_in_the_client_output(self):
        c = RedteamClient()
        res = c.generate(fixtures=["01_ok.json"])
        meta = res.meta()
        self.assertEqual(meta["prompt_file"], "redteam_v1.md")
        self.assertEqual(meta["prompt_sha256"], self.tpl.sha256)


class BoundTest(unittest.TestCase):
    def test_demo_numbers(self):
        n = P.demo_numbers()
        self.assertEqual(n["leak_ns"], 3_500_000)
        self.assertEqual(n["bound_ns"], 7_200_000)
        self.assertEqual(n["escape_rule_ns"], 13_700_000)   # B + S + P + R_cap

    def test_result_is_a_fixed_point_and_grows_with_each_input(self):
        w, leak = 10_000_000, 3_500_000

        def fixed(j0, groups):
            x = P.wakeup_bound_ns(j0, groups)
            self.assertEqual(x, j0 + sum((-(-x // gw) + 1) * gl for gw, gl in groups))
            return x

        base = fixed(200_000, [(w, leak)])
        self.assertGreater(fixed(400_000, [(w, leak)]), base)
        self.assertGreater(fixed(200_000, [(w, leak + 500_000)]), base)
        self.assertGreater(fixed(200_000, [(w, leak), (20_000_000, 1_000_000)]), base)
        self.assertGreater(fixed(200_000, [(w // 2, leak)]), base)     # a shorter window leaks more often
        self.assertEqual(fixed(200_000, [(2 * w, leak)]), base)        # still two windows overlap

    def test_overloaded_groups_have_no_bound(self):
        with self.assertRaises(ValueError):
            P.wakeup_bound_ns(0, [(1_000_000, 1_000_000)])


if __name__ == "__main__":
    unittest.main()
