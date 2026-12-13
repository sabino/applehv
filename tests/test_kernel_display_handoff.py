"""Build original fixtures and reject conflicting bootstrap addresses."""
from pathlib import Path
import shutil
import tempfile
import unittest
from scripts.build_pinephone_kernel_display_handoff import build, validate_addresses


class KernelDisplayHandoffTests(unittest.TestCase):
    def test_checked_arena_and_alignment(self):
        validate_addresses(0x50001000,0x50100000)
        for entry,args in ((0x40001000,0x50100000),(0x50001001,0x50100000),
                           (0x50001000,0x50100001),(0x57400000,0x50100000),
                           (0x50001000,0x50001000),(True,0x50100000)):
            with self.assertRaises(ValueError):validate_addresses(entry,args)

    def test_original_payload_build_and_no_overwrite(self):
        if not all(shutil.which(x) for x in ('clang','ld.lld','llvm-objcopy','llvm-nm','llvm-objdump')):
            self.skipTest('LLVM tools unavailable')
        with tempfile.TemporaryDirectory() as temp:
            out=Path(temp)/'image';report=build(out,0x50001000,0x50100000)
            self.assertFalse(report['physical_executed'])
            self.assertLess(report['image_size'],0x10000)
            self.assertIn(b'AARCH32 KERNEL HANDOFF',(out/'a32-kernel-handoff.bin').read_bytes())
            with self.assertRaises(FileExistsError):build(out,0x50001000,0x50100000)


if __name__=='__main__':unittest.main()
