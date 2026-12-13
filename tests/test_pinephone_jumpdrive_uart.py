"""Synthetic Omega2/Jumpdrive route tests; no device or SSH required."""

from types import SimpleNamespace
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

from scripts import pinephone_jumpdrive_uart as uart


class JumpdriveUartTests(unittest.TestCase):
    def test_command_requires_successful_exit_marker(self):
        with patch.object(uart.subprocess, "run", return_value=SimpleNamespace(
                stdout=b"Linux\n__AHV_DONE_541__:0:END\n/ # ")) as ssh:
            self.assertIn("Linux", uart.run("uname -a", 8))
            self.assertEqual(ssh.call_args.args[0][:2],
                             ["ssh", "applehv-omega2"])
        with patch.object(uart.subprocess, "run", return_value=SimpleNamespace(
                stdout=b"__AHV_DONE_541__:1:END")):
            with self.assertRaises(RuntimeError):
                uart.run("false", 8)

    def test_detached_staging_preflight_sets_peripheral_and_checks_disk(self):
        state = f"cat {uart.UDC}/state"
        mode = f"cat {uart.UDC}/device/mode"
        command = Mock(side_effect=["not attached\n", "", "configured\n",
                                    "b_peripheral\n"])
        result = uart.ensure_usb_peripheral(command=command,
                                             disk_exists=lambda: True,
                                             sleep=lambda _: None)
        self.assertEqual(result["state"], "configured")
        self.assertEqual(result["mode"], "b_peripheral")
        self.assertEqual([call.args[0] for call in command.call_args_list],
                         [state, f"echo peripheral > {uart.UDC}/device/mode",
                          state, mode])

    def test_configured_preflight_does_not_toggle_mode(self):
        command = Mock(side_effect=["configured\n", "configured\n",
                                    "b_peripheral\n"])
        result = uart.ensure_usb_peripheral(command=command,
                                             disk_exists=lambda: True,
                                             sleep=lambda _: None)
        self.assertEqual(result["state"], "configured")
        self.assertEqual(command.call_count, 3)

    def test_no_host_disk_fails_closed(self):
        command = Mock(side_effect=["not attached\n", "",
                                    "configured\n", "configured\n"])
        with self.assertRaisesRegex(RuntimeError, "did not configure"):
            uart.ensure_usb_peripheral(command=command,
                                        disk_exists=lambda: False,
                                        sleep=lambda _: None, attempts=2)

    def test_emmc_recovery_preflight_works_without_sd(self):
        with tempfile.TemporaryDirectory() as name:
            emmc, sd = Path(name) / "emmc", Path(name) / "absent-sd"
            emmc.touch()
            block_sysfs = Path(name) / "sys"
            (block_sysfs / emmc.name).mkdir(parents=True)
            (block_sysfs / emmc.name / "size").write_text("61071360\n")
            with patch.object(uart, "HOST_EMMC", emmc), \
                 patch.object(uart, "HOST_MICROSD", sd), \
                 patch.object(uart, "HOST_BLOCK_SYSFS", block_sysfs):
                command = Mock(side_effect=["configured\n", "configured\n", "b_peripheral\n"])
                result = uart.ensure_usb_peripheral(command=command, sleep=lambda _: None)
                self.assertEqual(result["host_emmc"], str(emmc))
                self.assertIsNone(result["host_microsd"])
                self.assertEqual(command.call_count, 3)
                command = Mock(side_effect=["configured\n", "configured\n"])
                with self.assertRaisesRegex(RuntimeError, "did not configure"):
                    uart.ensure_usb_peripheral(command=command, sleep=lambda _: None,
                                               attempts=1, require_microsd=True)

    def test_emmc_preflight_never_accepts_sd_alone(self):
        with tempfile.TemporaryDirectory() as name:
            emmc, sd = Path(name) / "absent-emmc", Path(name) / "sd"
            sd.touch()
            with patch.object(uart, "HOST_EMMC", emmc), \
                 patch.object(uart, "HOST_MICROSD", sd):
                command = Mock(side_effect=["configured\n", "configured\n"])
                with self.assertRaisesRegex(RuntimeError, "did not configure"):
                    uart.ensure_usb_peripheral(command=command, sleep=lambda _: None, attempts=1)

    def test_empty_sd_lun_is_absent_and_strict_sd_window_refuses_it(self):
        with tempfile.TemporaryDirectory() as name:
            root = Path(name)
            emmc, sd, block_sysfs = root / "emmc", root / "sd", root / "sys"
            for device, sectors in ((emmc, 61071360), (sd, 0)):
                device.touch()
                (block_sysfs / device.name).mkdir(parents=True)
                (block_sysfs / device.name / "size").write_text(str(sectors))
            with patch.object(uart, "HOST_EMMC", emmc), \
                 patch.object(uart, "HOST_MICROSD", sd), \
                 patch.object(uart, "HOST_BLOCK_SYSFS", block_sysfs):
                command = Mock(side_effect=["configured\n", "configured\n", "b_peripheral\n"])
                result = uart.ensure_usb_peripheral(command=command, sleep=lambda _: None)
                self.assertIsNone(result["host_microsd"])
                command = Mock(side_effect=["configured\n", "configured\n"])
                with self.assertRaisesRegex(RuntimeError, "did not configure"):
                    uart.ensure_usb_peripheral(command=command, sleep=lambda _: None,
                                               attempts=1, require_microsd=True)
                (block_sysfs / sd.name / "size").write_text("1048576000\n")
                command = Mock(side_effect=["configured\n", "configured\n", "b_peripheral\n"])
                self.assertEqual(uart.ensure_usb_peripheral(
                    command=command, sleep=lambda _: None, require_microsd=True
                )["host_microsd"], str(sd))

    def test_missing_or_malformed_host_capacity_fails_closed(self):
        with tempfile.TemporaryDirectory() as name:
            device, block_sysfs = Path(name) / "disk", Path(name) / "sys"
            device.touch()
            with patch.object(uart, "HOST_BLOCK_SYSFS", block_sysfs):
                self.assertFalse(uart.host_media_present(device))
                (block_sysfs / device.name).mkdir(parents=True)
                size = block_sysfs / device.name / "size"
                for text in ("invalid", "0", "-1"):
                    size.write_text(text)
                    self.assertFalse(uart.host_media_present(device))
                size.write_text("61071360\n")
                self.assertTrue(uart.host_media_present(device))


if __name__ == "__main__":
    unittest.main()
