"""Check the actual AArch32 cache helper object, not just its source text."""

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/native/pinephone-xnu-a53-cache/cache_enabled_a32.S"
REGION_SOURCE = ROOT / "platform/native/pinephone-xnu-a53-cache/cache_region_a32.S"


class A53CacheAssemblyTests(unittest.TestCase):
    def test_range_entry_uses_a53_ctr_and_has_no_stack_access(self):
        if not all(shutil.which(tool) for tool in
                   ("clang", "llvm-objdump", "llvm-nm")):
            self.skipTest("AArch32 LLVM tools unavailable")
        with tempfile.TemporaryDirectory() as directory:
            obj = Path(directory) / "region.o"
            subprocess.run(("clang", "--target=armv8a-none-eabi",
                            "-mcpu=cortex-a53", "-marm", "-mfloat-abi=soft",
                            "-mfpu=none", "-ffixed-r9", "-c",
                            str(REGION_SOURCE), "-o", str(obj)),
                           check=True, capture_output=True)
            dis = subprocess.check_output(("llvm-objdump", "-d", str(obj)),
                                          text=True)
            unresolved = subprocess.check_output(("llvm-nm", "-u", str(obj)),
                                                 text=True)
        self.assertEqual(unresolved.strip(), "")
        self.assertIn("<ahv_a53_clean_dcache_va_range>", dis)
        self.assertRegex(dis, r"mrc\s+p15, #0x0, r2, c0, c0, #0x0")
        self.assertRegex(dis, r"mrc\s+p15, #0x0, r2, c0, c0, #0x1")
        self.assertEqual(len(re.findall(r"mcr\s+p15, #0x0, r0, c7, c10, #0x1",
                                        dis)), 1)
        self.assertGreaterEqual(dis.count("dsb\tsy"), 2)
        instructions = [match.group(1) for line in dis.splitlines()
                        if (match := re.match(
                            r"\s+[0-9a-f]+:\s+[0-9a-f]{8}\s+(.+)$", line))]
        self.assertFalse(any(re.match(r"(str|stm|push|pop|ldr|ldm)\b", ins)
                             for ins in instructions))
        self.assertFalse(any(re.match(r"blx?\b", ins) for ins in instructions))
        self.assertIn("wfe", dis)
        self.assertIn("bx\tlr", dis)

    def test_cache_enabled_entry_has_no_calls_or_loop_stack_writes(self):
        if not all(shutil.which(tool) for tool in
                   ("clang", "llvm-objdump", "llvm-nm")):
            self.skipTest("AArch32 LLVM tools unavailable")
        with tempfile.TemporaryDirectory() as directory:
            obj = Path(directory) / "cache.o"
            subprocess.run(("clang", "--target=armv8a-none-eabi",
                            "-mcpu=cortex-a53", "-marm", "-mfloat-abi=soft",
                            "-mfpu=none", "-ffixed-r9", "-c", str(SOURCE),
                            "-o", str(obj)), check=True, capture_output=True)
            dis = subprocess.check_output(("llvm-objdump", "-d", str(obj)),
                                          text=True)
            unresolved = subprocess.check_output(("llvm-nm", "-u", str(obj)),
                                                 text=True)

        self.assertIn("<ahv_a53_clean_invalidate_all_enabled>", dis)
        self.assertIn("<ahv_a53_clean_all_enabled>", dis)
        self.assertEqual(unresolved.strip(), "")
        self.assertRegex(dis, r"mrc\s+p15, #0x1, r\d+, c0, c0, #0x1")
        self.assertRegex(dis, r"mrc\s+p15, #0x1, r\d+, c0, c0, #0x0")
        self.assertRegex(dis, r"mcreq\s+p15, #0x0, \w+, c7, c14, #0x2")
        self.assertRegex(dis, r"mcrne\s+p15, #0x0, \w+, c7, c10, #0x2")
        self.assertGreaterEqual(dis.count("dsb\tsy"), 2)
        self.assertIn("msr\tCPSR_fsxc", dis)
        instructions = [match.group(1) for line in dis.splitlines()
                        if (match := re.match(
                            r"\s+[0-9a-f]+:\s+[0-9a-f]{8}\s+(.+)$", line))]
        self.assertFalse(any(re.match(r"blx?\b", ins) for ins in instructions))
        first_barrier = next(i for i, ins in enumerate(instructions)
                             if ins.startswith("dsb"))
        final_barrier = max(i for i, ins in enumerate(instructions)
                            if ins.startswith("dsb"))
        self.assertLess(first_barrier, final_barrier)
        self.assertFalse(any(re.match(r"(str|stm|push)\b", ins)
                             for ins in instructions[first_barrier + 1:
                                                     final_barrier]))


if __name__ == "__main__":
    unittest.main()
