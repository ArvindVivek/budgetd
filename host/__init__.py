"""Host-side Python tools for Budgetd (Python standard library only).

host.redteam: the stress-test loop (model client, random baseline, pre-screen,
VM-result ingest). host.report: the evidence report generator.
"""


def fmt_ms(ns):
    """Nanoseconds as milliseconds with one decimal ("7.2 ms").

    Values that would round to 0.0 ms are shown in microseconds, so a small
    nonzero delay never reads as zero.
    """
    ns = int(ns)
    tenths = (abs(ns) + 50_000) // 100_000
    if ns != 0 and tenths == 0:
        return "%d us" % round(ns / 1000)
    sign = "-" if ns < 0 else ""
    return "%s%d.%d ms" % (sign, tenths // 10, tenths % 10)


def pct(part, whole):
    """Whole-number percent of part over whole, rounded half up ("58%")."""
    if whole <= 0:
        return "n/a"
    return "%d%%" % ((100 * int(part) + int(whole) // 2) // int(whole))
