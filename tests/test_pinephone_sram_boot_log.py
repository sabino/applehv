"""Synthetic retained SRAM journal cases: order, wrap, tears and bad dumps."""

import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

from scripts.decode_pinephone_sram_boot_log import (
    CAPACITY, DUMP_SIZE, HEADER_SIZE, MAGIC, decode,
)


ROOT = Path(__file__).resolve().parents[1]
DECODER = ROOT / "scripts/decode_pinephone_sram_boot_log.py"


def journal(next_seq: int, records=(), *, wrap_count=None, latest_stage=0):
    data = bytearray(DUMP_SIZE)
    wraps = next_seq // CAPACITY if wrap_count is None else wrap_count
    struct.pack_into("<8I", data, 0, MAGIC, 1, CAPACITY, next_seq,
                     wraps, latest_stage, 0, HEADER_SIZE)
    for seq, kind, payload, commit in records:
        slot = seq % CAPACITY
        event_word = (kind << 24) | (payload & 0xFFFFFF)
        struct.pack_into("<II", data, HEADER_SIZE + slot * 8,
                         event_word, seq + 1 if commit is None else commit)
    return bytes(data)


class SramBootLogTests(unittest.TestCase):
    def test_kernel_handoff_and_console_stage_names(self):
        stages = [100, 110, 111, 101, 105, 106, 102, 104]
        report = decode(journal(8, [(i, 1, value, None)
                                    for i, value in enumerate(stages)],
                                latest_stage=104), journal_address=0x12000)
        self.assertEqual([s["name"] for s in report["stages"]], [
            "aarch32_kernel_handoff", "xnu_entry_checkpoint",
            "xnu_before_tlbi_checkpoint", "xnu_first_console",
            "xnu_first_serial_return", "xnu_first_video_return",
            "xnu_guard_matched", "aarch32_kernel_handoff_rejected"])

    def test_handoff_stage_names_preserve_physical_sequence(self):
        stages = [73, 80, 81, 82, 83, 84]
        data = journal(len(stages), [(i, 1, stage, None)
                                   for i, stage in enumerate(stages)],
                       latest_stage=84)
        report = decode(data, journal_address=0x12000)
        self.assertEqual([s["name"] for s in report["stages"]], [
            "aarch64_handoff_ready", "aarch32_display_entry",
            "aarch32_descriptor_accepted", "aarch32_frame_one_complete",
            "aarch32_frame_two_complete", "aarch32_handoff_rejected"])

    def test_stage_console_status_order_and_exact_bytes(self):
        data = journal(6, [
            (0, 1, 1, None), (1, 2, ord("A"), None),
            (2, 2, 10, None), (3, 3, 0xFFFFFE, None),
            (4, 1, 9, None), (5, 2, 0xFF, None),
        ], latest_stage=9)
        report = decode(data)
        self.assertEqual(data[:4], b"AHV1")
        self.assertEqual([event["seq"] for event in report["events"]], list(range(6)))
        self.assertEqual(report["stages"],
                         [{"seq": 0, "stage": 1, "name": "real_start_header"},
                          {"seq": 4, "stage": 9, "name": "chip_boot_exit"}])
        self.assertEqual(report["latest_stage_observed"], 9)
        self.assertEqual(report["latest_stage_observed_name"], "chip_boot_exit")
        self.assertEqual(report["console_bytes_hex"], "410aff")
        self.assertEqual(report["return_statuses"], [{"seq": 3, "status": -2}])
        self.assertEqual(report["missing_slots"], [])
        self.assertEqual(report["partial_slots"], [])
        self.assertEqual(report["dump_sha256"], hashlib.sha256(data).hexdigest())

    def test_wrap_keeps_chronological_live_window(self):
        next_seq = CAPACITY + 3
        records = [(seq, 1, seq, None) for seq in range(3, next_seq)]
        data = journal(next_seq, records, latest_stage=next_seq - 1)
        report = decode(data)
        self.assertEqual(report["live_sequence_start"], 3)
        self.assertEqual(report["older_records_outside_window"], 3)
        self.assertEqual(report["events"][0]["seq"], 3)
        self.assertEqual(report["events"][-1]["seq"], next_seq - 1)
        self.assertEqual(len(report["events"]), CAPACITY)
        self.assertEqual(report["header"]["wrap_count"], 1)

    def test_torn_slot_and_header_lag_do_not_invent_events(self):
        # At wrap boundary the count can lag after next_seq becomes 508.
        data = journal(CAPACITY, [(CAPACITY - 2, 1, 7, 0),
                                  (CAPACITY - 1, 2, 65, None)],
                       wrap_count=0, latest_stage=8)
        report = decode(data)
        self.assertEqual(report["header"]["expected_wrap_count"], 1)
        self.assertEqual(report["partial_slots"][0]["seq"], CAPACITY - 2)
        self.assertEqual(report["events"], [{"seq": CAPACITY - 1,
                                              "slot": CAPACITY - 1,
                                              "kind": 2, "payload": 65,
                                              "type": "console", "byte": 65}])
        self.assertEqual(len(report["missing_slots"]), CAPACITY - 2)
        self.assertIsNone(report["latest_stage_observed"])
        self.assertEqual(report["header"]["latest_stage"], 8)
        self.assertEqual(report["sram_address"], "0x28000")

    def test_overwritten_commit_is_missing_not_spurious_event(self):
        data = journal(2, [(0, 1, 5, 99), (1, 1, 6, None)])
        report = decode(data)
        self.assertEqual([event["seq"] for event in report["events"]], [1])
        self.assertEqual(report["missing_slots"][0]["observed_commit"], 99)

    def test_new_a1_address_and_rsb_stage_labels(self):
        data = journal(5, [(0, 1, 44, None), (1, 1, 46, None),
                           (2, 1, 48, None), (3, 1, 52, None),
                           (4, 1, 53, None)], latest_stage=53)
        report = decode(data, journal_address=0x12000)
        self.assertEqual(report["sram_address"], "0x12000")
        self.assertEqual([stage["name"] for stage in report["stages"]],
                         ["rsb_begin", "pmic_id_begin", "pmic_id_accepted",
                          "ccu_security_before_el3", "ccu_security_after_el3"])
        self.assertEqual(report["header"]["latest_stage_name"],
                         "ccu_security_after_el3")

    def test_backlight_and_framebuffer_diagnostic_labels_with_word_halves(self):
        data = journal(9, [(0, 1, 54, None), (1, 3, 0x8000, None),
                           (2, 3, 0x0001, None), (3, 1, 60, None),
                           (4, 3, 0x1234, None), (5, 3, 0x5678, None),
                           (6, 1, 70, None), (7, 3, 0xabcd, None),
                           (8, 3, 0x0002, None)], latest_stage=70)
        report = decode(data, journal_address=0x12000)
        self.assertEqual([stage["name"] for stage in report["stages"]],
                         ["r_prcm_apb0_gate_before_backlight",
                          "pl10_mux_after_render",
                          "framebuffer_last_pixel_after_render"])
        self.assertEqual([item["status"] for item in report["return_statuses"]],
                         [0x8000, 1, 0x1234, 0x5678, 0xabcd, 2])
        self.assertEqual(report["header"]["latest_stage_name"],
                         "framebuffer_last_pixel_after_render")

    def test_rejects_bad_size_header_and_committed_kind(self):
        valid = journal(1, [(0, 1, 3, None)], latest_stage=3)
        with self.assertRaisesRegex(ValueError, "exactly"):
            decode(valid[:-1])
        for offset, value in ((0, 0), (4, 2), (8, 507), (24, 1), (28, 64)):
            broken = bytearray(valid)
            struct.pack_into("<I", broken, offset, value)
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                decode(bytes(broken))
        with self.assertRaisesRegex(ValueError, "wrap_count"):
            decode(journal(1, [(0, 1, 3, None)], wrap_count=1))
        with self.assertRaisesRegex(ValueError, "Unknown committed"):
            decode(journal(1, [(0, 4, 3, None)]))
        with self.assertRaisesRegex(ValueError, "one byte"):
            decode(journal(1, [(0, 2, 0x100, None)]))

    def test_cli_print_and_exclusive_output(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            dump = root / "sram.bin"
            out = root / "decoded.json"
            dump.write_bytes(journal(1, [(0, 1, 4, None)], latest_stage=4))
            command = [sys.executable, str(DECODER), "--dump", str(dump),
                       "--out", str(out)]
            subprocess.run(command, cwd=ROOT, check=True, capture_output=True)
            self.assertEqual(json.loads(out.read_text())["stages"],
                             [{"seq": 0, "stage": 4,
                               "name": "chip_boot_enter"}])
            self.assertEqual(json.loads(out.read_text())["sram_address"],
                             "0x28000")
            duplicate = subprocess.run(command, cwd=ROOT, capture_output=True)
            self.assertNotEqual(duplicate.returncode, 0)
            self.assertEqual(json.loads(out.read_text())["stages"],
                             [{"seq": 0, "stage": 4,
                               "name": "chip_boot_enter"}])

            new_out = root / "decoded-a1.json"
            subprocess.run([sys.executable, str(DECODER), "--dump", str(dump),
                            "--journal-address", "0x12000", "--out", str(new_out)],
                           cwd=ROOT, check=True, capture_output=True)
            self.assertEqual(json.loads(new_out.read_text())["sram_address"],
                             "0x12000")
            with self.assertRaisesRegex(ValueError, "Unsupported"):
                decode(dump.read_bytes(), journal_address=0x18000)


if __name__ == "__main__":
    unittest.main()
