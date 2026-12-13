"""Check the real original MMU transition object and its ordered operations."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-a53-mmu/short_descriptor_a32.S'


class A53ShortDescriptorTest(unittest.TestCase):
    def test_real_object_has_ordered_stackless_switch_and_enable(self):
        if not all(shutil.which(tool) for tool in ('clang', 'llvm-objdump', 'llvm-nm')):
            self.skipTest('AArch32 LLVM tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            obj = Path(temporary) / 'transition.o'
            subprocess.run(['clang', '--target=armv8a-none-eabi', '-mcpu=cortex-a53',
                            '-marm', '-c', str(SOURCE), '-o', str(obj)],
                           check=True, capture_output=True)
            dis = subprocess.check_output(['llvm-objdump', '-d', str(obj)], text=True)
            self.assertEqual(subprocess.check_output(['llvm-nm', '-u', str(obj)],
                                                     text=True).strip(), '')
        bodies = {name: re.search(r'<' + name + r'>:\n(.*?)(?=\n\n|\Z)', dis, re.S).group(1)
                  for name in ('ahv_a53_switch_short_descriptor_tables',
                               'ahv_a53_enable_short_descriptor_mmu')}
        for body in bodies.values():
            self.assertNotRegex(body, r'\b(push|pop|ldr|str|ldm|stm|bl|blx|vldr|vstr)\b')
            self.assertIn('bx\tlr', body)
            self.assertRegex(body, r'mvn\tr0, #(0x)?0\b')
            self.assertGreaterEqual(body.count('dsb\tsy'), 2)
            self.assertGreaterEqual(body.count('isb\tsy'), 2)
        switch = bodies['ahv_a53_switch_short_descriptor_tables']
        ttbr0 = switch.index('mcr\tp15, #0x0, r0, c2, c0, #0x0')
        ttbr1 = switch.index('mcr\tp15, #0x0, r1, c2, c0, #0x1')
        tlbi = switch.index('mcr\tp15, #0x0, r2, c8, c7, #0x0')
        self.assertLess(switch.index('dsb\tsy'), ttbr0)
        self.assertLess(ttbr0, ttbr1)
        self.assertLess(ttbr1, switch.index('isb\tsy'))
        self.assertLess(switch.index('isb\tsy'), tlbi)
        self.assertIn('dsb\tsy', switch[tlbi:])
        enable = bodies['ahv_a53_enable_short_descriptor_mmu']
        control = enable.index('mcr\tp15, #0x0, r0, c1, c0, #0x0')
        self.assertLess(enable.index('mcr\tp15, #0x0, r1, c3, c0, #0x0'), control)
        self.assertRegex(enable[control:], r'c1, c0, #0x0\n.*isb\tsy\n.*mrc\tp15')


if __name__ == '__main__':
    unittest.main()
