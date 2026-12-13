"""Exercise live UART streaming using an original synthetic subprocess."""
import hashlib
import io
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from scripts.run_pinephone_xnu_tree_diagnostic import WORK, rtc_arguments, run


class PinephoneLiveUartTest(unittest.TestCase):
    def test_rtc_base_is_strict_and_uses_virtual_time(self):
        self.assertEqual(rtc_arguments(None), [])
        self.assertEqual(rtc_arguments('2024-02-29T12:34:56'),
                         ['-rtc', 'base=2024-02-29T12:34:56,clock=vm'])
        for invalid in ('2023-02-29T12:34:56', '2024-02-29T12:34:56,clock=host',
                        '2024-2-29T12:34:56'):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                rtc_arguments(invalid)

    def test_live_output_is_complete_without_replaying_existing_bytes(self):
        WORK.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=WORK) as temporary:
            root = Path(temporary)
            qemu = root / 'synthetic-qemu'
            qemu.write_text('#!/usr/bin/env python3\n'
                            'from pathlib import Path\nimport time\n'
                            'with Path("uart0.txt").open("wb") as out:\n'
                            ' out.write(b"first\\n"); out.flush()\n'
                            ' time.sleep(.15)\n'
                            ' out.write(b"second\\n"); out.flush()\n'
                            ' time.sleep(10)\n')
            qemu.chmod(0o700)
            inputs = [root / name for name in
                      ('image', 'dtb', 'kernel', 'tree', 'bootargs')]
            for path in inputs:
                path.write_bytes(b'original synthetic fixture')
            expected = hashlib.sha256(inputs[0].read_bytes()).hexdigest()
            sink = io.BytesIO()
            with patch('sys.stdout', SimpleNamespace(buffer=sink)):
                report = run(qemu, inputs[0], inputs[1], inputs[2], expected,
                             inputs[3], expected, inputs[4], expected,
                             root / 'output', timeout=1, live_uart=True)
            self.assertEqual(sink.getvalue(), b'first\nsecond\n')
            self.assertTrue(report['stopped_by_timeout'])
            self.assertEqual(report['last_uart_lines'], ['first', 'second'])
            self.assertEqual(report['uart_bytes'], len(sink.getvalue()))


if __name__ == '__main__':
    unittest.main()
