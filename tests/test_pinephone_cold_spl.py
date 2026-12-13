"""Safety checks for the repeatable post-ROM PinePhone SPL diagnostic."""

import hashlib
from pathlib import Path
import tempfile
import unittest

from scripts.run_pinephone_cold_spl import check_inputs, run


class PinePhoneColdSPLTests(unittest.TestCase):
    def test_sram_boot_media_copy_preserves_source_and_emmc(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            qemu = root / "fake-qemu"
            qemu.write_text("#!/bin/sh\nexit 0\n")
            qemu.chmod(0o700)
            spl = root / "spl.bin"
            source = bytearray(32768)
            source[4:12] = b"eGON.BT0"
            spl.write_bytes(source)
            dtb = root / "pinephone.dtb"
            dtb.write_bytes(bytes.fromhex("d00dfeed00000008"))
            emmc = root / "emmc.img"
            with emmc.open("wb") as stream:
                stream.truncate(0x28008)
            with emmc.open("r+b") as stream:
                stream.seek(0x20000)
                stream.write(source)
                stream.seek(0x28000)
                stream.write(bytes.fromhex("d00dfeed00000028"))

            before = hashlib.sha256(emmc.read_bytes()).hexdigest()
            report = run(qemu, spl, dtb, emmc, root / "result", seconds=1,
                         boot_media=0x12)

            self.assertEqual(spl.read_bytes(), source)
            self.assertEqual(hashlib.sha256(emmc.read_bytes()).hexdigest(), before)
            self.assertTrue(report["emmc_sample_unchanged"])
            self.assertTrue(report["source_spl_matches_emmc_spl"])
            self.assertFalse(report["injected_spl_matches_emmc_spl"])
            injected = (root / "result/spl-postrom.bin").read_bytes()
            self.assertEqual([i for i, (old, new) in enumerate(zip(source, injected))
                              if old != new], [0x28])
            self.assertEqual(injected[0x28], 0x12)

    def test_block_device_input_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "regular file"):
            check_inputs(Path("/dev/null"), Path("/dev/null"),
                         Path("/dev/null"), Path("/dev/null"))


if __name__ == "__main__":
    unittest.main()
