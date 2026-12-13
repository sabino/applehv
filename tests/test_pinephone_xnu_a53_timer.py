"""Build acceptance for the A53 adapter after an observed SIMD boot fault."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from scripts.build_pinephone_xnu_a53_timer import build


class PinephoneXNUTimerTest(unittest.TestCase):
    def test_build_excludes_simd_and_keeps_private_link_targets_unresolved(self):
        programs = ('clang', 'ld.lld', 'llvm-nm', 'llvm-objdump')
        if not all(shutil.which(program) for program in programs):
            self.skipTest('AArch32 LLVM build tools unavailable')
        with tempfile.TemporaryDirectory() as temp:
            report = build(Path(temp) / 'adapter')
            self.assertTrue(report['passed'], report)
            self.assertFalse(report['simd_instruction_found'])
            self.assertEqual(report['unresolved_symbols'],
                             ['xnu_cpu_signal_handler',
                              'xnu_decrementer_entry'])
            self.assertGreater(report['adapter_bytes'], 0)
            self.assertFalse(report['apple_code_executed'])
            self.assertFalse(report['xnu_integrated'])

    def test_build_refuses_to_overwrite_evidence(self):
        with tempfile.TemporaryDirectory() as temp:
            out = Path(temp) / 'adapter'
            out.mkdir()
            sentinel = out / 'preserve'
            sentinel.write_text('unchanged')
            with self.assertRaises(FileExistsError):
                build(out)
            self.assertEqual(sentinel.read_text(), 'unchanged')

    def test_unexpected_ns_irq_masks_and_eois_instead_of_parking(self):
        if not all(shutil.which(program) for program in ('clang', 'llvm-objdump')):
            self.skipTest('AArch32 LLVM build tools unavailable')
        source = (Path(__file__).resolve().parents[1] /
                  'platform/native/pinephone-xnu-a53-timer/timebase.S')
        with tempfile.TemporaryDirectory() as temp:
            obj = Path(temp) / 'timebase.o'
            subprocess.run(['clang', '--target=armv8a-none-eabi',
                            '-mcpu=cortex-a53', '-marm', '-c', str(source),
                            '-o', str(obj)], check=True, capture_output=True)
            dis = subprocess.run(['llvm-objdump', '-d', str(obj)], check=True,
                                 capture_output=True, text=True).stdout
        irq = dis.split('<a53_xnu_irq_handler>:', 1)[1].split('\n\n', 1)[0]
        self.assertIn('str\tr3, [r0, #0x180]', irq)
        self.assertEqual(irq.count('str\tr4, [r5, #0x10]'), 2)
        self.assertIn('dsb\tsy', irq)
        self.assertIn('pop\t{r4, r5, r6, pc}', irq)

    def test_combined_ns_irq_object_preserves_irq_abi(self):
        programs = ('clang', 'llvm-objdump')
        if not all(shutil.which(program) for program in programs):
            self.skipTest('AArch32 LLVM build tools unavailable')
        source = (Path(__file__).resolve().parents[1] /
                  'platform/native/pinephone-xnu-a53-timer/timebase-ns.S')
        with tempfile.TemporaryDirectory() as temp:
            obj = Path(temp) / 'timebase-ns.o'
            subprocess.run(['clang', '--target=armv8a-none-eabi',
                            '-mcpu=cortex-a53', '-marm', '-mfloat-abi=soft',
                            '-mfpu=none', '-c', str(source), '-o', str(obj)],
                           check=True, capture_output=True)
            dis = subprocess.run(['llvm-objdump', '-dr', str(obj)], check=True,
                                 capture_output=True, text=True).stdout
        irq = dis.split('<a53_xnu_ns_irq_handler>:', 1)[1].split(
            '<a53_xnu_ns_unexpected_fiq>:', 1)[0]
        self.assertEqual(irq.count('ldr\tr4, [r5, #0xc]'), 1)  # one IAR
        self.assertIn('cmp\tr6, #30', irq)
        self.assertIn('cmp\tr6, #1', irq)
        self.assertEqual(irq.count('str\tr4, [r5, #0x10]'), 2)  # full IAR EOI
        self.assertEqual(irq.count('R_ARM_CALL\txnu_cpu_signal_handler'), 2)
        self.assertIn('push\t{r4, r5, r6, r7, r8, lr}', irq)
        self.assertEqual(irq.count('pop\t{r4, r5, r6, r7, r8, pc}'), 2)
        self.assertNotIn('r9', irq)


if __name__ == '__main__':
    unittest.main()
