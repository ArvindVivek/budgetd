"""The evidence report: golden file, the stalled-window column, and the header lines."""
import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path

import rt_support
from host import fmt_ms, pct
from host.report import report as R

FIX = rt_support.FIXTURES / "report"
B = 7_200_000
HEAD = "seq,release_ns,start_ns,end_ns,delay_ns,response_ns,miss"


def csv_text(delays_ms, period_ms=10, work_ms=1):
    """Rows for releases at 5 ms + k*period (so release k is in window k of 10 ms windows)."""
    rows = [HEAD]
    for k, d in enumerate(delays_ms):
        rel = (5 + k * period_ms) * 1_000_000
        delay = int(d * 1_000_000)
        resp = delay + work_ms * 1_000_000
        rows.append("%d,%d,%d,%d,%d,%d,%d" % (k, rel, rel + delay, rel + resp, delay, resp,
                                             1 if resp > period_ms * 1_000_000 else 0))
    return "\n".join(rows) + "\n"


def window(k, stalled=0):
    return "t=%d group=g event=window used_us=2000 restored=1 stalled=%d late_us=0 changed=0" % (
        (k + 1) * 10_000_000, stalled)


def exhausted(k):
    return "t=%d group=g event=exhausted used_us=2000 overshoot_us=700 reaction_us=60 threads=1 senders=0" % (
        k * 10_000_000 + 3_000_000)


class RunDir:
    """A temporary run folder with one scenario called X."""
    def __init__(self, delays_ms, events=None, source="vm", rule_ns=B, extra=None):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        sc = {"csv": "X.csv", "rule_ns": rule_ns}
        (self.dir / "X.csv").write_text(csv_text(delays_ms))
        if events is not None:
            sc["events"] = "X.events"
            (self.dir / "X.events").write_text("\n".join(events) + "\n")
        run = {"source": source, "bound_ns": B, "scenarios": {"X": sc}}
        run.update(extra or {})
        (self.dir / "run.json").write_text(json.dumps(run))

    def report(self):
        return R.build_report(self.dir)

    def scenario(self):
        run = R.load_run(self.dir)
        return R.analyze(self.dir, run)[0]

    def close(self):
        self.tmp.cleanup()


class GoldenTest(unittest.TestCase):
    def test_fixture_run_matches_the_golden_file(self):
        expected = (FIX / "expected.md").read_text(encoding="utf-8")
        self.assertEqual(R.build_report(FIX), expected)

    def test_command_line_writes_the_same_report(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "report.md"
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = R.main([str(FIX), "--out", str(out)])
            self.assertEqual(rc, 0)
            self.assertEqual(out.read_text(encoding="utf-8"),
                             (FIX / "expected.md").read_text(encoding="utf-8"))

    def test_command_line_error_for_a_folder_without_run_json(self):
        with tempfile.TemporaryDirectory() as d:
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                rc = R.main([d])
            self.assertEqual(rc, 2)
            self.assertIn("run.json", err.getvalue())

    def test_report_is_deterministic(self):
        self.assertEqual(R.build_report(FIX), R.build_report(FIX))


class ValuesTest(unittest.TestCase):
    def test_raw_and_relative_to_the_bound(self):
        self.assertEqual(R._delay_cell({"max_delay_ns": 4_200_000}, B), "4.2 ms, 58% of B = 7.2 ms")

    def test_format_helpers(self):
        self.assertEqual(fmt_ms(7_200_000), "7.2 ms")
        self.assertEqual(fmt_ms(210_000), "0.2 ms")
        self.assertEqual(fmt_ms(12_700_000), "12.7 ms")
        self.assertEqual(fmt_ms(20_000), "20 us")
        self.assertEqual(fmt_ms(0), "0.0 ms")
        self.assertEqual(pct(4_200_000, B), "58%")
        self.assertEqual(pct(1, 2), "50%")
        self.assertEqual(pct(1, 0), "n/a")

    def test_event_lines_are_parsed_and_junk_is_skipped(self):
        ev = R.parse_event_line("t=10 group=g event=window stalled=1 late_us=5")
        self.assertEqual((ev["t"], ev["event"], ev["stalled"]), (10, "window", "1"))
        for junk in ("", "# comment", "hello world", "t=x event=window", "t=5 group=g"):
            self.assertIsNone(R.parse_event_line(junk))


class StalledColumnTest(unittest.TestCase):
    def check(self, delays, events, **kw):
        r = RunDir(delays, events, **kw)
        self.addCleanup(r.close)
        return r.scenario()

    def test_a_window_flagged_in_an_event_is_left_out_of_the_second_column(self):
        # Release 2 is 9 ms late, and its window carries stalled=1 and an exhausted event.
        s = self.check([0.2, 0.2, 9.0, 0.2],
                       [window(0), window(1), exhausted(2), window(2, stalled=1), window(3)])
        self.assertEqual(s["all"]["releases"], 4)
        self.assertEqual(s["kept"]["releases"], 3)
        self.assertEqual(s["all"]["max_delay_ns"], 9_000_000)
        self.assertEqual(s["kept"]["max_delay_ns"], 200_000)
        self.assertEqual(s["detail"]["stalled_by_event"], 1)
        self.assertEqual(s["detail"]["stalled_by_late_release"], 0)

    def test_a_late_release_in_a_window_without_exhausted_counts_as_stalled(self):
        s = self.check([0.2, 8.0, 0.2], [window(0), window(1), window(2)])
        self.assertEqual(s["kept"]["releases"], 2)
        self.assertEqual(s["detail"]["stalled_by_late_release"], 1)
        self.assertEqual(s["detail"]["stalled_by_event"], 0)

    def test_a_late_release_in_a_window_with_exhausted_is_a_real_result(self):
        s = self.check([0.2, 8.0, 0.2], [window(0), exhausted(1), window(1), window(2)])
        self.assertEqual(s["kept"]["releases"], 3)
        self.assertEqual(s["kept"]["max_delay_ns"], 8_000_000)
        self.assertEqual(s["detail"]["stalled"], 0)

    def test_a_delay_of_exactly_b_is_not_late(self):
        s = self.check([0.2, 7.2, 0.2], [window(0), window(1), window(2)])
        self.assertEqual(s["detail"]["stalled"], 0)

    def test_misses_in_stalled_windows_leave_the_second_column(self):
        s = self.check([0.2, 12.0, 0.2], [window(0), window(1, stalled=1), window(2)])
        self.assertEqual(s["all"]["misses"], 1)
        self.assertEqual(s["kept"]["misses"], 0)
        self.assertEqual(s["verdict_all"], "FAIL")
        self.assertEqual(s["verdict_kept"], "pass")

    def test_both_flags_on_one_window_count_once(self):
        s = self.check([0.2, 12.0, 0.2], [window(0), window(1, stalled=1), window(2)])
        self.assertEqual(s["detail"]["stalled"], 1)
        self.assertEqual(s["detail"]["stalled_by_late_release"], 0)

    def test_releases_after_the_last_window_event_share_one_open_window(self):
        s = self.check([0.2, 0.2, 8.0, 0.2], [window(0), window(1)])   # releases 2 and 3 are after it
        self.assertEqual(s["kept"]["releases"], 2)
        self.assertEqual(s["detail"]["windows"], 3)

    def test_without_an_event_log_both_columns_are_equal(self):
        s = self.check([0.2, 12.0, 0.2], None)
        self.assertIsNone(s["detail"])
        self.assertEqual(s["all"], s["kept"])

    def test_a_run_with_stalls_says_so_in_its_title(self):
        r = RunDir([0.2, 12.0], [window(0), window(1, stalled=1)], extra={"title": "Run X"})
        self.addCleanup(r.close)
        first = r.report().splitlines()[0]
        self.assertEqual(first, "# Run X (this run had stalled windows)")

    def test_a_run_without_stalls_has_a_plain_title(self):
        r = RunDir([0.2, 3.0], [window(0), window(1)], extra={"title": "Run X"})
        self.addCleanup(r.close)
        self.assertEqual(r.report().splitlines()[0], "# Run X")
        self.assertIn("Stalled windows: 0 of 2.", r.report())

    def test_headline_is_the_all_windows_column(self):
        r = RunDir([0.2, 12.0], [window(0), window(1, stalled=1)])
        self.addCleanup(r.close)
        text = r.report()
        head = text.split("## Headline (all windows)")[1].split("##")[0]
        self.assertIn("12.0 ms, 167% of B = 7.2 ms", head)
        self.assertIn("FAIL", head)


class HeaderLinesTest(unittest.TestCase):
    VM = ("All numbers come from a QNX 8.0 guest under QEMU/KVM inside WSL2 on a Windows 11 PC, "
          "measured against our own pre-registered bound; they are not QNX performance claims.")

    def test_vm_runs_say_it_once(self):
        r = RunDir([0.2], [window(0)], source="vm")
        self.addCleanup(r.close)
        self.assertEqual(r.report().count(self.VM), 1)

    def test_simulator_runs_do_not_claim_a_vm(self):
        r = RunDir([0.2], [window(0)], source="simulator")
        self.addCleanup(r.close)
        text = r.report()
        self.assertNotIn("QEMU", text)
        self.assertNotIn("QNX 8.0 guest", text)
        self.assertIn("host simulator", text)

    def test_the_ai_provider_is_never_named(self):
        for src in ("vm", "simulator"):
            r = RunDir([0.2], [window(0)], source=src)
            self.addCleanup(r.close)
            low = r.report().lower()
            for word in ("anthropic", "claude", "opus", "sonnet"):
                self.assertNotIn(word, low)
        self.assertNotIn("anthropic", (FIX / "expected.md").read_text().lower())


class BadInputTest(unittest.TestCase):
    def test_bad_source_bound_and_empty_scenarios(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "run.json"
            for doc in ({"source": "lab", "bound_ns": B, "scenarios": {"X": {}}},
                        {"source": "vm", "bound_ns": 0, "scenarios": {"X": {}}},
                        {"source": "vm", "bound_ns": B, "scenarios": {}}):
                p.write_text(json.dumps(doc))
                with self.assertRaises(R.ReportError):
                    R.load_run(d)

    def test_missing_csv_and_wrong_header(self):
        r = RunDir([0.2], None)
        self.addCleanup(r.close)
        (r.dir / "X.csv").write_text("a,b\n1,2\n")
        with self.assertRaises(R.ReportError):
            r.report()
        (r.dir / "X.csv").unlink()
        with self.assertRaises(R.ReportError):
            r.report()

    def test_a_non_number_in_the_csv_names_the_line(self):
        r = RunDir([0.2], None)
        self.addCleanup(r.close)
        (r.dir / "X.csv").write_text(HEAD + "\n0,5000000,5200000,6200000,oops,1200000,0\n")
        with self.assertRaises(R.ReportError) as cm:
            r.report()
        self.assertIn("line 2", str(cm.exception))


if __name__ == "__main__":
    unittest.main()
