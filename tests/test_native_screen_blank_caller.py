"""Synthetic controls for the bounded SpringBoard dim-caller trace."""

import copy
import importlib.util
from pathlib import Path
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "scripts/check_native_screen_blank_caller.py"
SPEC = importlib.util.spec_from_file_location("check_native_screen_blank_caller", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


def synthetic_trace():
    return {
        "inputs_unchanged": True, "physical_pinephone_executed": False,
        "gdb_exit_code": 0, "qemu_exit_code": 0,
        "events": [
            {"event": "display.postcopy", "elapsed_seconds": 1.0,
             "sequence": 4, "selected_surface": "0x1000"},
            {"event": "LayerKit.screenBlanked", "elapsed_seconds": 1.2,
             "r0": "0x1", "user_frames": [
                 {"returnpc": hex(pc)} for pc in MODULE.DIM_CALL_CHAIN]},
            {"event": "display.postcopy", "elapsed_seconds": 1.7,
             "sequence": 5, "selected_surface": "0x0",
             "swap_flags": MODULE.BLANK_MASKS.copy()},
        ],
    }


class ScreenBlankCallerTest(unittest.TestCase):
    def test_dim_chain_precedes_guest_black(self):
        result = MODULE.check_trace(synthetic_trace())
        self.assertEqual(result["null_sequence"], 5)
        self.assertEqual(result["request_to_null_seconds"], 0.5)
        report = synthetic_trace()
        report["events"].insert(2, {
            "event": "display.postcopy", "elapsed_seconds": 1.4,
            "sequence": 5, "selected_surface": "0x2000"})
        report["events"][3]["sequence"] = 6
        self.assertEqual(MODULE.check_trace(report)["visible_sequence"], 5)

    def test_unblank_or_other_caller_does_not_identify_dim_timer(self):
        report = synthetic_trace()
        report["events"][1]["r0"] = "0x0"
        with self.assertRaisesRegex(ValueError, "no screen-blank request"):
            MODULE.check_trace(report)
        report = synthetic_trace()
        report["events"][1]["user_frames"][3]["returnpc"] = "0xa404"
        with self.assertRaisesRegex(ValueError, "not the measured dim chain"):
            MODULE.check_trace(report)

    def test_order_and_command_must_match(self):
        report = synthetic_trace()
        report["events"][1], report["events"][2] = (
            report["events"][2], report["events"][1])
        with self.assertRaisesRegex(ValueError, "not ordered"):
            MODULE.check_trace(report)
        report = synthetic_trace()
        report["events"][2]["swap_flags"]["0x84"] = "0x0"
        with self.assertRaisesRegex(ValueError, "unexpected swap command"):
            MODULE.check_trace(report)

    def test_rejects_uncontrolled_or_physical_capture(self):
        for field, value in (("inputs_unchanged", False),
                             ("physical_pinephone_executed", True),
                             ("gdb_exit_code", 1)):
            report = copy.deepcopy(synthetic_trace())
            report[field] = value
            with self.assertRaises(ValueError):
                MODULE.check_trace(report)


if __name__ == "__main__":
    unittest.main()
