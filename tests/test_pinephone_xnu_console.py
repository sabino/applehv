"""Synthetic AHV1 console milestone controls; no firmware strings or device."""

from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from check_pinephone_xnu_console import check  # noqa: E402
from decode_pinephone_sram_boot_log import CAPACITY, MAGIC  # noqa: E402


def journal(events, *, latest=102, wrap=0, torn=None):
    data = bytearray(4096)
    struct.pack_into("<8I", data, 0, MAGIC, 1, CAPACITY, len(events), wrap,
                     latest, 0, 32)
    for index, (kind, payload) in enumerate(events):
        struct.pack_into("<2I", data, 32 + index * 8,
                         (kind << 24) | payload,
                         0 if torn == index else index + 1)
    return bytes(data)


def success(*, diagnostics=True):
    events = [(1, 73), (1, 100), (3, 2028), (1, 101)]
    if diagnostics:
        events += [(1, 105), (1, 106)]
    events += [(2, ord("x")), (1, 102)]
    events += [(3, value) for value in (1, 4, 4, 0, 1)]
    return events


class XnuConsoleEvidenceTests(unittest.TestCase):
    def test_entry_checkpoints_require_complete_ordered_pair(self):
        for checkpoints, passed in (([110, 111], True),
                                     ([110, 111, 113, 112], True),
                                     ([110, 111, 112, 113], False), ([110], False),
                                     ([111, 110], False), ([111], False)):
            events = success()
            events[3:3] = [(1, stage) for stage in checkpoints]
            with self.subTest(checkpoints=checkpoints):
                self.assertEqual(check(journal(events))["passed"], passed)

    def test_accepts_ordered_console_and_optional_diagnostics(self):
        for diagnostics in (False, True):
            with self.subTest(diagnostics=diagnostics):
                report = check(journal(success(diagnostics=diagnostics)))
                self.assertTrue(report["passed"])
                self.assertEqual(report["console_bytes_between_markers"], 1)
                self.assertEqual(report["guard_status_tuple"], [1, 4, 4, 0, 1])
                self.assertFalse(report["physical_execution_inferred"])
                self.assertFalse(report["recovery_assessed"])
                self.assertFalse(report["os_boot_inferred"])

    def test_stage100_alone_is_not_a_console(self):
        report = check(journal([(1, 73), (1, 100)], latest=100))
        self.assertFalse(report["passed"])
        self.assertEqual(report["console_bytes_between_markers"], 0)

    def test_rejects_bad_order_missing_console_and_unknown_stage(self):
        for events in (
                [(1, 101), (2, 88), (1, 100), (1, 102)],
                [(1, 100), (1, 101), (1, 102)],
                [(1, 100), (1, 101), (1, 107), (2, 88), (1, 102)],
                [(1, 100), (1, 101), (1, 106), (1, 105), (2, 88), (1, 102)]):
            with self.subTest(events=events):
                events += [(3, value) for value in (1, 1, 1, 0, 1)]
                self.assertFalse(check(journal(events))["passed"])

    def test_rejects_guard_status_mismatch_and_extra_tail(self):
        base = success()
        for values in ((0, 4, 4, 0, 1), (1, 0, 0, 0, 1),
                       (1, 4, 3, 0, 1), (1, 4, 4, 1, 1),
                       (1, 4, 4, 0, 0)):
            with self.subTest(values=values):
                changed = base[:-5] + [(3, value) for value in values]
                self.assertFalse(check(journal(changed))["passed"])
        self.assertFalse(check(journal(base + [(2, ord("y"))]))["passed"])
        self.assertFalse(check(journal(base[:-1]))["passed"])

    def test_rejects_torn_wrapped_and_wrong_latest(self):
        events = success()
        self.assertFalse(check(journal(events, torn=3))["passed"])
        full = [(2, ord("a"))] * (CAPACITY - len(events)) + events
        self.assertEqual(len(full), CAPACITY)
        self.assertFalse(check(journal(full, wrap=1))["passed"])
        self.assertFalse(check(journal(events, latest=101))["passed"])
        with self.assertRaises(ValueError):
            check(journal(events)[:-1])

    def test_cli_refuses_output_overwrite(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            raw = root / "journal.bin"
            out = root / "report.json"
            raw.write_bytes(journal(success()))
            command = [sys.executable, str(ROOT / "scripts/check_pinephone_xnu_console.py"),
                       "--dump", str(raw), "--out", str(out)]
            first = subprocess.run(command, capture_output=True)
            self.assertEqual(first.returncode, 0, first.stderr)
            before = out.read_bytes()
            second = subprocess.run(command, capture_output=True)
            self.assertNotEqual(second.returncode, 0)
            self.assertEqual(out.read_bytes(), before)


if __name__ == "__main__":
    unittest.main()
