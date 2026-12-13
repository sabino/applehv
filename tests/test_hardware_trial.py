import copy
import hashlib
from pathlib import Path
import tempfile
from types import SimpleNamespace
import subprocess
import unittest
import zlib

from applehv.hardware_trial import SLOTS, input_header, validate_plan
from applehv.kernel_entry import CONTRACTS
from scripts import build_pinephone_xnu_native_buttons as input_builder


class HardwareTrialTests(unittest.TestCase):
    def test_continuing_boot_requires_released_usb_and_sensor_ownership(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as d:
            directory = Path(d)
            (directory / 'trial_abi.h').write_text(''.join(
                f'#define AHV_TRIAL_{name} {value}u\n' for value, name in enumerate(
                    ('SENSOR_OPEN', 'SENSOR_PROBE', 'SENSOR_SAMPLE', 'SENSOR_CLEANUP'), 1)))
            exe = directory / 'trial'
            subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-DAHV_TRIAL_HOST_TEST', '-I', str(directory), '-I',
                str(root / 'platform/native/pinephone-xnu-usb'),
                str(root / 'platform/native/pinephone-xnu-usb/native_trial.c'),
                str(root / 'tests/usb_native_trial_test.c'), '-o', str(exe)],
                check=True, capture_output=True, text=True)
            for scenario in range(5):
                subprocess.run([str(exe), str(scenario)], check=True,
                               capture_output=True, text=True)

    def plan(self, directory):
        plan = dict(version=1, build='7E18', kernel_sha256=CONTRACTS['7E18'].kernel_sha256,
                    timed_watchdog=False, publication=False, completion_reboot=False,
                    hardware_executed=False)
        for name, (base, limit) in SLOTS.items():
            data = b'original synthetic payload and explicit zeros' + bytes(20)
            path = Path(directory) / name; path.write_bytes(data)
            symbols = ({'ahv_hardware_trial_run': base,
                        'ahv_hardware_trial_cleanup': base + 4} if name == 'usb' else {})
            plan[name] = dict(path=str(path), base=base, limit=limit, bytes=len(data),
                              sha256=hashlib.sha256(data).hexdigest(),
                              crc32=zlib.crc32(data), symbols=symbols)
        return plan

    def test_payload_mutation_fails_before_emitting_entry_addresses(self):
        with tempfile.TemporaryDirectory() as d:
            plan = self.plan(d)
            header = input_header(plan)
            self.assertIn('#define AHV_HARDWARE_TRIAL_RUN 0xc07f0000u', header)
            Path(plan['sensor']['path']).write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'payload.*sensor'):
                input_header(plan)

    def test_reserved_ranges_and_unpublished_scope_are_fixed(self):
        with tempfile.TemporaryDirectory() as d:
            p = self.plan(d)
            for key, value in (('version', True), ('publication', True),
                                ('timed_watchdog', True), ('completion_reboot', True)):
                bad = copy.deepcopy(p); bad[key] = value
                with self.assertRaisesRegex(ValueError, 'plan'):
                    validate_plan(bad)
            bad = copy.deepcopy(p); bad['usb']['base'] += 0x10000
            with self.assertRaisesRegex(ValueError, 'payload.*usb'):
                validate_plan(bad)
            bad = copy.deepcopy(p); bad['usb']['symbols']['ahv_hardware_trial_run'] |= 1
            with self.assertRaisesRegex(ValueError, 'ARM lifecycle'):
                validate_plan(bad)
            bad = copy.deepcopy(p); bad['usb']['symbols']['leak'] = 0xc0801000
            with self.assertRaisesRegex(ValueError, 'outside'):
                validate_plan(bad)

    def test_temporary_trial_cannot_enter_legacy_input_profile(self):
        with self.assertRaisesRegex(ValueError, 'exact 7E18 phone halt'):
            input_builder.build(SimpleNamespace(build='4A102', profile='phone',
                native_poweroff=False, hardware_trial_plan='/no-file-access'))


if __name__ == '__main__':
    unittest.main()
