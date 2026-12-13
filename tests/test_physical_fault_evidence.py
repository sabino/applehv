"""Check that physical fault claims remain tied to inspectable evidence."""

import hashlib
import json
from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]
RECORD = ROOT / "validation/pinephone-native-physical-fault-2026-09-25.json"


class PhysicalFaultEvidenceTest(unittest.TestCase):
    def test_private_evidence_hashes_and_claim_limits(self):
        report = json.loads(RECORD.read_text())
        self.assertEqual(report["schema_version"], 1)
        self.assertEqual([run["name"] for run in report["runs"]], [
            "AFE-only",
            "combined AFE and PPI30/SGI1 callback",
            "combined bundle with terminal synchronous-exception painter",
            "combined bundle with calibrated synchronous-exception readout",
        ])
        for run in report["runs"]:
            for item in (run["evidence"], run.get("representative_frame"),
                         run.get("lossless_analysis"), run.get("decoder"),
                         run.get("physical_stage"), run.get("reboot")):
                if item is None:
                    continue
                self.assertRegex(item["sha256"], re.compile(r"^[0-9a-f]{64}$"))
                path = ROOT / item["path"]
                if path.exists():
                    self.assertEqual(hashlib.sha256(path.read_bytes()).hexdigest(),
                                     item["sha256"], item["path"])
        painter = report["runs"][2]
        self.assertEqual(painter["fault_class"], "Data Abort")
        self.assertFalse(painter["fault_pc_verified"])
        self.assertFalse(painter["dfar_verified"])
        self.assertFalse(painter["dfsr_verified"])
        calibrated = report["runs"][3]
        self.assertTrue(all(calibrated[key] for key in (
            "fault_pc_verified", "dfar_verified", "dfsr_verified")))
        self.assertEqual((calibrated["fault_pc"], calibrated["dfar"],
                          calibrated["dfsr"], calibrated["sync"]),
                         ("0xc0142816", "0xef6b2000", "0x00000007",
                          "0xa5c39e71"))
        self.assertTrue(report["calibrated_diagnostic"]["physical_executed"])


if __name__ == "__main__":
    unittest.main()
