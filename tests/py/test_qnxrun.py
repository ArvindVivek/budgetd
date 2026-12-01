"""host.report.qnxrun: attribution of late releases and budgetd's own CPU use."""
import tempfile
import unittest
from pathlib import Path

import rt_support  # noqa: F401  (puts the repo on sys.path)
from host.report import qnxrun

S = 1_000_000_000


def make_run(d, windows_late):
    """Three late releases at 1 s, 2 s and 3 s (delay 8 ms, rule 5 ms).

    The canary was late in the bucket of the first. budgetd's window events
    were late (3 ms) next to the second. Nothing explains the third."""
    d.mkdir(parents=True)
    rows = ["seq,release_ns,start_ns,end_ns,delay_ns,response_ns,miss"]
    for i, t in enumerate([S, 2 * S, 3 * S, 4 * S]):
        late = i < 3
        delay = 8_000_000 if late else 100_000
        rows.append("%d,%d,%d,%d,%d,%d,0" % (i, t, t + delay, t + delay + 1_000_000,
                                              delay, delay + 1_000_000))
    (d / "loop.csv").write_text("\n".join(rows) + "\n")
    can = ["bucket_ns,wakes,max_late_ns,skipped_ticks"]
    for t in [S, 2 * S, 3 * S, 4 * S]:
        can.append("%d,10,%d,0" % (t, 3_000_000 if t == S else 100_000))
    (d / "canary.csv").write_text("\n".join(can) + "\n")
    ev = []
    for k in range(0, 4 * S, 10_000_000):
        late = 3000 if windows_late and k == 2 * S else 100
        ev.append("t=%d group=g event=window used_us=0 restored=0 stalled=0 late_us=%d changed=0"
                  % (k, late))
    (d / "events.log").write_text("\n".join(ev) + "\n")
    (d / "verdict.txt").write_text("S: 4 releases, 3 misses, longest start delay 8000000 ns "
                                   "(rule 5000000 ns): FAIL; canary: x\n")


class AttributionTest(unittest.TestCase):
    def test_three_way_split(self):
        with tempfile.TemporaryDirectory() as t:
            d = Path(t) / "S2"
            make_run(d, True)
            row, _, _ = qnxrun.summarize(d, "S2")
            self.assertEqual(row["late_with_canary"], 1)
            self.assertEqual(row["late_without_canary"], 2)
            self.assertEqual(row["late_budgetd_events_late"], 1)
            self.assertEqual(row["late_attributable_to_group"], 1)

    def test_nothing_is_excused_without_late_events(self):
        with tempfile.TemporaryDirectory() as t:
            d = Path(t) / "S2"
            make_run(d, False)
            row, _, _ = qnxrun.summarize(d, "S2")
            self.assertEqual(row["late_budgetd_events_late"], 0)
            self.assertEqual(row["late_attributable_to_group"], 2)

    def test_a_gap_between_window_events_counts_as_budgetd_late(self):
        wins = [(0, 100, 0), (60_000_000, 100, 0)]
        self.assertTrue(qnxrun.budgetd_late_near(wins, [0, 60_000_000], 10_000_000, 20_000_000))

    def test_gzipped_events_are_read(self):
        import gzip
        with tempfile.TemporaryDirectory() as t:
            d = Path(t) / "S2"
            make_run(d, True)
            raw = (d / "events.log").read_bytes()
            (d / "events.log").unlink()
            with gzip.open(d / "events.log.gz", "wb") as f:
                f.write(raw)
            row, _, _ = qnxrun.summarize(d, "S2")
            self.assertEqual(row["late_budgetd_events_late"], 1)


class OvershootTest(unittest.TestCase):
    """overshoot_summary: windows above the registered 1.5 ms and what explains them."""

    def make(self, d, canary0_late_ns):
        d.mkdir(parents=True)
        ev = []
        # 98 ordinary exhaustions, one at 1.8 ms (excess 0.3 ms), one at 2.6 ms (excess 1.1 ms)
        for i in range(98):
            ev.append("t=%d group=g event=exhausted used_us=2900 overshoot_us=%d reaction_us=50 "
                      "threads=2 senders=0 poll_late_us=600" % ((i + 1) * 10_000_000, 900 + i % 5))
        ev.append("t=%d group=g event=exhausted used_us=3800 overshoot_us=1800 reaction_us=50 "
                  "threads=2 senders=0 poll_late_us=1500" % (2 * S))
        ev.append("t=%d group=g event=exhausted used_us=4600 overshoot_us=2600 reaction_us=50 "
                  "threads=2 senders=0 poll_late_us=2300" % (3 * S))
        (d / "events.log").write_text("\n".join(ev) + "\n")
        if canary0_late_ns is not None:
            rows = ["bucket_start_ns,wakes,max_late_ns,skipped_ticks"]
            for t, late in ((2 * S - 2_000_000, canary0_late_ns[0]),
                            (3 * S - 3_000_000, canary0_late_ns[1])):
                rows.append("%d,1,%d,0" % (t, late))
            (d / "canary0.csv").write_text("\n".join(rows) + "\n")

    def test_every_window_over_the_limit_is_explained_by_a_late_canary(self):
        with tempfile.TemporaryDirectory() as t:
            d = Path(t) / "S2"
            self.make(d, (700_000, 2_000_000))
            o = qnxrun.overshoot_summary(d)
            self.assertEqual(o["n"], 100)
            self.assertEqual(o["over"], 2)
            self.assertEqual(o["unexplained"], 0)
            self.assertEqual(o["max_us"], 2600)
            self.assertEqual(o["canary0_max_late_ns"], 2_000_000)

    def test_a_canary_that_was_not_late_enough_explains_nothing(self):
        with tempfile.TemporaryDirectory() as t:
            d = Path(t) / "S2"
            self.make(d, (700_000, 800_000))     # 0.8 ms late cannot explain 1.1 ms of excess
            o = qnxrun.overshoot_summary(d)
            self.assertEqual(o["over"], 2)
            self.assertEqual(o["unexplained"], 1)

    def test_without_the_second_canary_nothing_is_claimed(self):
        with tempfile.TemporaryDirectory() as t:
            d = Path(t) / "S2"
            self.make(d, None)
            o = qnxrun.overshoot_summary(d)
            self.assertEqual(o["over"], 2)
            self.assertEqual(o["unexplained"], "")

    def test_no_exhaustions_no_summary(self):
        with tempfile.TemporaryDirectory() as t:
            d = Path(t) / "S0"
            d.mkdir()
            self.assertIsNone(qnxrun.overshoot_summary(d))


class CpuTest(unittest.TestCase):
    def test_budgetd_cpu_share_from_the_two_snapshots(self):
        head = "     pid name   sid  start time   utime  stime cutime cstime\n"
        with tempfile.TemporaryDirectory() as t:
            d = Path(t)
            (d / "budgetd_times_start.txt").write_text(
                head + " 12 tmp/budgetd/bin/budgetd 3 Dec 01 06:37  0.100  0.000  0.000  0.000\n")
            (d / "budgetd_times_end.txt").write_text(
                head + " 12 tmp/budgetd/bin/budgetd 3 Dec 01 06:37  0.600  0.000  0.000  0.000\n")
            secs, share = qnxrun.budgetd_cpu(d)
            self.assertAlmostEqual(secs, 0.5)
            self.assertAlmostEqual(share, 0.01)

    def test_no_snapshots_no_numbers(self):
        with tempfile.TemporaryDirectory() as t:
            self.assertIsNone(qnxrun.budgetd_cpu(Path(t)))


if __name__ == "__main__":
    unittest.main()
