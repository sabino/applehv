"""Synthetic QMP/QTest responses for the SRAM A1 window checker."""

from pathlib import Path
import tempfile
import unittest

from scripts.check_pinephone_sram import (JOURNAL_BASE, SRAM_BASE, SRAM_SIZE,
                                         exercise, physical_bytes)


class FakeMemory:
    def __init__(self):
        self.bytes = bytearray(SRAM_BASE + SRAM_SIZE + 4)
        self.bytes[SRAM_BASE - 4:SRAM_BASE] = b"LEFT"
        self.bytes[-4:] = b"RGHT"
        self.corrupt_neighbor = False

    def qmp(self, name, arguments=None):
        assert name == "pmemsave"
        start = arguments["val"]
        end = start + arguments["size"]
        Path(arguments["filename"]).write_bytes(self.bytes[start:end])
        return {"return": {}}

    def qtest(self, line):
        operation, address, value = line.split()
        start = int(address, 0)
        number = int(value, 0)
        self.bytes[start:start + (1 if operation == "writeb" else 4)] = (
            number.to_bytes(1 if operation == "writeb" else 4, "little"))
        if self.corrupt_neighbor:
            self.bytes[SRAM_BASE - 1] = 0


class SramCheckerTests(unittest.TestCase):
    def test_bounded_writes_and_journal(self):
        memory = FakeMemory()
        with tempfile.TemporaryDirectory() as temp:
            report = exercise(Path(temp), memory.qmp, memory.qtest)
        self.assertEqual(report["first_last_bytes"], [0xa5, 0x5a])
        self.assertEqual(report["journal_magic"], "AHV1")
        self.assertEqual(memory.bytes[JOURNAL_BASE:JOURNAL_BASE + 8],
                         b"AHV1\x01\x00\x00\x00")
        self.assertTrue(report["neighbors_unchanged"])
        self.assertFalse(report["reset_retention_tested"])

    def test_neighbor_change_is_rejected(self):
        memory = FakeMemory()
        memory.corrupt_neighbor = True
        with tempfile.TemporaryDirectory() as temp:
            with self.assertRaisesRegex(RuntimeError, "below SRAM changed"):
                exercise(Path(temp), memory.qmp, memory.qtest)

    def test_pmemsave_error_and_short_read_are_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            with self.assertRaisesRegex(RuntimeError, "QMP failed"):
                physical_bytes(root, lambda *_: {"error": "failed"},
                               SRAM_BASE, 4, "error.bin")

            def short_save(_, arguments):
                Path(arguments["filename"]).write_bytes(b"\x00")
                return {"return": {}}

            with self.assertRaisesRegex(RuntimeError, "returned 1 != 4"):
                physical_bytes(root, short_save, SRAM_BASE, 4, "short.bin")


if __name__ == "__main__":
    unittest.main()
