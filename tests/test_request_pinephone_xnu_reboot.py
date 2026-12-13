"""Guard the host UART reboot command against stale or completed boots."""

import os
from pathlib import Path
from unittest.mock import patch
import sys
import tempfile
import time
import unittest

from scripts.capture_pinephone_uart import main as capture_main, omega_command
from scripts.request_pinephone_xnu_reboot import (
    ACCEPTED, JUMPDRIVE, MACH, READY, TOKEN,
    active_listener_capture_length,
)


class UartRebootRequestTests(unittest.TestCase):
    def test_capture_command_and_no_overwrite(self):
        self.assertIn('python3 -c ', omega_command(60))
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'uart.raw'
            path.write_bytes(b'existing capture')
            with patch.object(sys, 'argv', ['capture_pinephone_uart.py',
                                            '--out', str(path)]), \
                    patch('scripts.capture_pinephone_uart.subprocess.Popen') as start:
                with self.assertRaises(FileExistsError):
                    capture_main()
                start.assert_not_called()
            self.assertEqual(path.read_bytes(), b'existing capture')

    def test_token_fits_one_receive_fifo(self):
        self.assertLessEqual(len(TOKEN), 16)

    def test_only_a_fresh_active_listener_allows_a_request(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'uart.raw'
            now = time.time()
            path.write_bytes(JUMPDRIVE + READY)
            self.assertEqual(active_listener_capture_length(path, now), path.stat().st_size)
            path.write_bytes(READY + ACCEPTED)
            with self.assertRaisesRegex(ValueError, 'active'):
                active_listener_capture_length(path, now)
            path.write_bytes(READY + MACH)
            with self.assertRaisesRegex(ValueError, 'active'):
                active_listener_capture_length(path, now)
            path.write_bytes(READY)
            os.utime(path, (now - 60, now - 60))
            with self.assertRaisesRegex(ValueError, 'stale'):
                active_listener_capture_length(path, now)


if __name__ == '__main__':
    unittest.main()
