"""Cross-build and inspect the privileged AArch32 MMU helper's actual ABI."""

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "platform/native/pinephone-xnu-a53-mmu/legacy_ap_a32.S"
INCLUDE = SOURCE.parent
SYMBOL = "ahv_a53_enable_legacy_short_descriptor_ap"


class A53LegacyAPAssemblyTests(unittest.TestCase):
    def test_linkable_a32_helper_preserves_abi_and_orders_cp15_updates(self):
        tools = ("clang", "ld.lld", "llvm-objdump", "llvm-nm")
        if not all(shutil.which(tool) for tool in tools):
            self.skipTest("AArch32 LLVM tools unavailable")

        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            caller = out / "caller.c"
            caller.write_text(
                '#include "legacy_ap_a32.h"\n'
                f'uint32_t probe(void) {{ return {SYMBOL}(); }}\n'
            )
            common = ("clang", "--target=armv8a-none-eabi",
                      "-mcpu=cortex-a53", "-marm", "-mfloat-abi=soft",
                      "-mfpu=none", "-ffixed-r9", "-ffreestanding")
            for src, obj in ((SOURCE, out / "helper.o"),
                             (caller, out / "caller.o")):
                subprocess.run((*common, "-I", str(INCLUDE), "-c", str(src),
                                "-o", str(obj)), check=True, capture_output=True)
            elf = out / "test.elf"
            subprocess.run(("ld.lld", "-e", "probe", "-o", str(elf),
                            str(out / "caller.o"), str(out / "helper.o")),
                           check=True, capture_output=True)
            self.assertEqual(subprocess.check_output(
                ("llvm-nm", "-u", str(elf)), text=True).strip(), "")
            dis = subprocess.check_output(("llvm-objdump", "-d", str(elf)),
                                          text=True)

        self.assertIn(f"<{SYMBOL}>", dis)
        body = dis.split(f"<{SYMBOL}>:\n", 1)[1].split("\n\n", 1)[0]
        instructions = [match.group(1).strip() for line in body.splitlines()
                        if (match := re.match(
                            r"\s+[0-9a-f]+:\s+[0-9a-f]{8}\s+(.+)$", line))]
        self.assertGreaterEqual(len(instructions), 10)
        self.assertEqual(sum("mrc\tp15" in ins and "c1, c0, #0x0" in ins
                             for ins in instructions), 2)
        self.assertEqual(sum("mcr\tp15" in ins and "c1, c0, #0x0" in ins
                             for ins in instructions), 1)
        self.assertEqual(sum("mcr\tp15" in ins and "c8, c7, #0x0" in ins
                             for ins in instructions), 1)
        self.assertEqual(sum(ins.startswith("dsb\tsy") for ins in instructions), 3)
        self.assertEqual(sum(ins.startswith("isb\tsy") for ins in instructions), 1)
        self.assertRegex("\n".join(instructions),
                         r"bic\s+r0, r0, #536870912\norr\s+r0, r0, #32")
        self.assertEqual(instructions[-1], "bx\tlr")
        for ins in instructions:
            self.assertFalse(re.search(r"\b(r(?:[1-9]|1[0-2])|sp|pc)\b", ins), ins)
            self.assertFalse(re.match(r"(ldr|str|ldm|stm|push|pop|blx?)\b", ins), ins)
        self.assertLess(next(i for i, ins in enumerate(instructions)
                             if ins.startswith("bic")),
                        next(i for i, ins in enumerate(instructions)
                             if ins.startswith("mcr") and "c8, c7" in ins))


if __name__ == "__main__":
    unittest.main()
