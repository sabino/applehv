import copy
import hashlib
import json
import unittest

from applehv.native_bindings import TABLE
from applehv.input_bindings import (
    emit_input_header, validate_input_bindings, validate_power_bindings,
    verify_input_prefixes,
)
from applehv.touch_bindings import validate_touch_bindings, verify_touch_prefixes


class NativeInputBindingTests(unittest.TestCase):
    def profiles(self):
        return json.loads(TABLE.read_text())['profiles'].values()

    def guarded_image(self, source):
        profile = copy.deepcopy(source)
        data = {}
        touch = profile['input']['touch']
        records = list(profile['input']['symbols'].values())
        records += [h['original'] for h in profile['input']['hooks'].values()]
        records += list(profile['power']['symbols'].values())
        records += list(touch['symbols'].values())
        records += [h['original'] for h in touch['entry_hooks'] + touch['pointer_hooks']]
        records += list((touch['logical_spi'] or {}).values())
        for record in records:
            address = int(record['address'], 16) & ~1
            raw = b'prefix-' + address.to_bytes(4, 'little') + b'-safe'
            self.assertEqual(len(raw), 16)
            data[address, 16] = raw
            record['prefix_sha256'] = hashlib.sha256(raw).hexdigest()
        for callers in touch['callers'].values():
            for record in callers:
                address = (int(record['return_address'], 16) & ~1) - 8
                raw = address.to_bytes(4, 'little') + b'call'
                data[address, 8] = raw
                record['prefix_sha256'] = hashlib.sha256(raw).hexdigest()
        binding = profile['input']
        table = int(binding['symbols']['button_vtable']['address'], 16)
        for hook in binding['hooks'].values():
            data[table + hook['slot'], 4] = int(hook['original']['address'], 16).to_bytes(4, 'little')
        data[table + binding['layout']['button_event_slot'], 4] = int(binding['symbols']['hid_event']['address'], 16).to_bytes(4, 'little')
        for hook in touch['pointer_hooks']:
            data[int(hook['address'], 16), 4] = int(hook['original']['address'], 16).to_bytes(4, 'little')
        return profile, data

    def test_both_exact_profiles_generate_one_shared_adapter_header(self):
        for profile in self.profiles():
            with self.subTest(kernel=profile['kernel_sha256']):
                validate_input_bindings(profile)
                validate_power_bindings(profile)
                validate_touch_bindings(profile)
                header = emit_input_header(profile)
                self.assertIn('#define AHV_INPUT_HID_EVENT ', header)
                self.assertIn('#define AHV_Z2_IS_FRAME_DATA(c) ', header)
                self.assertIn('#define AHV_POWER_RELEASE_SLOT ', header)
                changed = copy.deepcopy(profile)
                changed['kernel_sha256'] = '0' * 64
                with self.assertRaisesRegex(ValueError, 'exact reviewed kernel'):
                    emit_input_header(changed)

    def test_instruction_data_and_callsite_guards_fail_closed(self):
        for source in self.profiles():
            profile, data = self.guarded_image(source)
            read = lambda address, size: data.get((address, size), b'')
            verify_input_prefixes(profile, read)
            verify_touch_prefixes(profile, read)
            changed = dict(data)
            address = int(profile['power']['symbols']['boolean_false']['address'], 16)
            changed[address, 16] = b'changed-pointer!'
            with self.assertRaisesRegex(ValueError, 'boolean_false'):
                verify_input_prefixes(profile, lambda a, n: changed.get((a, n), b''))
            caller = profile['input']['touch']['callers']['ack'][0]
            address = (int(caller['return_address'], 16) & ~1) - 8
            changed = dict(data)
            changed[address, 8] = b''
            with self.assertRaisesRegex(ValueError, 'caller prefix'):
                verify_touch_prefixes(profile, lambda a, n: changed.get((a, n), b''))

    def test_7e18_requires_guarded_registry_attachment_and_legacy_is_unchanged(self):
        for source in self.profiles():
            modern = source['kernel_sha256'].startswith('f36a88d6')
            header = emit_input_header(source)
            self.assertEqual('#define AHV_POWER_ATTACH ' in header, modern)
            if modern:
                changed = copy.deepcopy(source)
                del changed['power']['symbols']['attach']
                with self.assertRaisesRegex(ValueError, 'native power symbol'):
                    validate_power_bindings(changed)
                profile, data = self.guarded_image(source)
                entry = int(profile['power']['symbols']['attach']['address'], 16) & ~1
                data[entry, 16] = bytes(16)
                with self.assertRaisesRegex(ValueError, 'attach'):
                    verify_input_prefixes(profile, lambda a, n: data.get((a, n), b''))

    def test_changed_hid_vtable_is_rejected_even_with_valid_entry_code(self):
        for source in self.profiles():
            profile, data = self.guarded_image(source)
            table = int(profile['input']['symbols']['button_vtable']['address'], 16)
            data[table + profile['input']['layout']['button_event_slot'], 4] = bytes(4)
            with self.assertRaisesRegex(ValueError, 'HID dispatch'):
                verify_input_prefixes(profile, lambda a, n: data.get((a, n), b''))

    def test_accepted_mapper_redirect_is_tied_to_exact_derived_image(self):
        source = next(p for p in self.profiles() if p['input']['image_prefixes'])
        profile, data = self.guarded_image(source)
        image_sha = next(iter(profile['input']['image_prefixes']))
        raw = b'native-mapper-42'
        self.assertEqual(len(raw), 16)
        address = int(profile['input']['symbols']['map_io']['address'], 16) & ~1
        data[address, 16] = raw
        profile['input']['image_prefixes'][image_sha]['map_io'] = hashlib.sha256(raw).hexdigest()
        read = lambda a, n: data.get((a, n), b'')
        verify_input_prefixes(profile, read, kernel_image_sha256=image_sha)
        with self.assertRaisesRegex(ValueError, 'map_io'):
            verify_input_prefixes(profile, read, kernel_image_sha256='0' * 64)

    def test_power_units_and_portable_guard_policy_cannot_drift(self):
        for source in self.profiles():
            for key, value in (('limit_ma', 1500), ('monitor_ms', 3000),
                               ('restore_order', ['bc', 'current']),
                               ('reapply_after_failure', True)):
                profile = copy.deepcopy(source)
                profile['power']['usb_input'][key] = value
                with self.assertRaisesRegex(ValueError, 'guard policy'):
                    validate_power_bindings(profile)
            profile = copy.deepcopy(source)
            profile['power']['units']['voltage'] = 'uV'
            with self.assertRaisesRegex(ValueError, 'units'):
                validate_power_bindings(profile)

    def test_touch_transport_rejects_unbounded_or_unclassified_payloads(self):
        for source in self.profiles():
            profile = copy.deepcopy(source)
            profile['input']['touch']['transport']['raw_max'] = 65540
            with self.assertRaisesRegex(ValueError, 'transfer bounds'):
                validate_touch_bindings(profile)
            profile = copy.deepcopy(source)
            del profile['input']['touch']['callers']['frame_data']
            with self.assertRaisesRegex(ValueError, 'caller role'):
                validate_touch_bindings(profile)
            profile = copy.deepcopy(source)
            profile['input']['touch']['pointer_hooks'].pop()
            with self.assertRaisesRegex(ValueError, 'hook set'):
                validate_touch_bindings(profile)

    def test_screenshot_chord_is_selected_by_exact_build(self):
        for profile in self.profiles():
            modern = profile.get('build') == '7E18' or profile['kernel_sha256'] == (
                'f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9')
            self.assertEqual(profile['input']['screenshot_chord'],
                             'home-power' if modern else 'home-ringer')
            self.assertIn(f'#define AHV_INPUT_SCREENSHOT_MODE {int(modern)}\n',
                          emit_input_header(profile))
            changed = copy.deepcopy(profile)
            changed['input']['screenshot_chord'] = 'home-ringer' if modern else 'home-power'
            with self.assertRaisesRegex(ValueError, 'Screenshot chord'):
                emit_input_header(changed)


if __name__ == '__main__':
    unittest.main()
