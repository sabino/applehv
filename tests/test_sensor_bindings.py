import copy
import hashlib
import json
import re
import tempfile
import zlib
from pathlib import Path
import unittest

from applehv.kernel_entry import CONTRACTS
from applehv.sensor_bindings import (TABLE, METHODS, METACLASS_OBJECTS,
                                     DIAGNOSTIC_ANCHORS, emit_sensor_header, require_sensor_provider,
                                     select_sensor_bindings,
                                     validate_sensor_bindings,
                                     verify_sensor_prefixes)


class SensorBindingTests(unittest.TestCase):
    def profile(self):
        return select_sensor_bindings(CONTRACTS['7E18'].kernel_sha256, '7E18')

    def synthetic_fixture(self):
        profile = copy.deepcopy(self.profile())
        memory = {}
        for record in profile['symbols'].values():
            address = int(record['address'], 16) & ~1
            for offset in range(16):
                memory[address + offset] = (address + offset) & 255
        for name, target in METACLASS_OBJECTS.items():
            address = int(profile['symbols'][name]['address'], 16)
            for offset, byte in enumerate(target.to_bytes(4, 'little')):
                memory[address + offset] = byte
        for symbol, length in (('accelerometer_vtable', 'vtable_bytes'),
                               ('parent_vtable', 'parent_vtable_bytes')):
            table = int(profile['symbols'][symbol]['address'], 16)
            for offset in range(profile['layout'][length]):
                memory[table + offset] = 0x5b
        parent_methods = dict(parent_init='service_init_slot',
                              parent_start='service_start_slot',
                              parent_get_workloop='parent_get_workloop_slot')
        for symbol, methods in (('accelerometer_vtable', METHODS),
                                 ('parent_vtable', parent_methods)):
            table = int(profile['symbols'][symbol]['address'], 16)
            for name, key in methods.items():
                value = int(profile['symbols'][name]['address'], 16).to_bytes(4, 'little')
                for offset, byte in enumerate(value):
                    memory[table + profile['layout'][key] + offset] = byte

        def read(address, length):
            try:
                return bytes(memory[address + offset] for offset in range(length))
            except KeyError:
                return b''
        for record in profile['symbols'].values():
            raw = read(int(record['address'], 16) & ~1, 16)
            record['prefix_sha256'] = hashlib.sha256(raw).hexdigest()
        return profile, memory, read

    def test_exact_build_and_hash_selection_has_no_legacy_fallback(self):
        self.assertFalse(self.profile()['native_provider_ready'])
        for sha, build in (('0' * 64, '7E18'),
                           (CONTRACTS['7E18'].kernel_sha256, '4A102'),
                           (CONTRACTS['4A102'].kernel_sha256, '4A102')):
            with self.assertRaises(ValueError):
                select_sensor_bindings(sha, build)

    def test_publication_stays_gated_despite_valid_static_bindings(self):
        with self.assertRaisesRegex(NotImplementedError, 'TWI1'):
            require_sensor_provider(self.profile())
        p = self.profile(); p['native_provider_ready'] = True
        with self.assertRaisesRegex(ValueError, 'cannot be enabled'):
            validate_sensor_bindings(p)

    def test_synthetic_prefix_and_method_guards_fail_closed(self):
        p = copy.deepcopy(self.profile()); data = {}
        for record in p['symbols'].values():
            address = int(record['address'], 16) & ~1
            raw = b'sensor-' + address.to_bytes(4, 'little') + b'-safe'
            self.assertEqual(len(raw), 16)
            record['prefix_sha256'] = hashlib.sha256(raw).hexdigest()
            data[address, 16] = raw
        for name, target in METACLASS_OBJECTS.items():
            address = int(p['symbols'][name]['address'], 16)
            raw = target.to_bytes(4, 'little') + data[address, 16][4:]
            data[address, 16] = raw
            data[address, 4] = raw[:4]
            p['symbols'][name]['prefix_sha256'] = hashlib.sha256(raw).hexdigest()
        table = int(p['symbols']['accelerometer_vtable']['address'], 16)
        for name, layout_key in METHODS.items():
            data[table + p['layout'][layout_key], 4] = int(
                p['symbols'][name]['address'], 16).to_bytes(4, 'little')
        parent = int(p['symbols']['parent_vtable']['address'], 16)
        for name, slot in (('parent_init', 'service_init_slot'),
                           ('parent_start', 'service_start_slot'),
                           ('parent_get_workloop', 'parent_get_workloop_slot')):
            data[parent + p['layout'][slot], 4] = int(
                p['symbols'][name]['address'], 16).to_bytes(4, 'little')
        read = lambda address, length: data.get((address, length), b'')
        verify_sensor_prefixes(p, read)
        slot = table + p['layout']['sample_slot']; data[slot, 4] = bytes(4)
        with self.assertRaisesRegex(ValueError, 'method pointer.*sample'):
            verify_sensor_prefixes(p, read)
        address = int(p['symbols']['uptime']['address'], 16) & ~1
        data[address, 16] = b'changed'
        with self.assertRaisesRegex(ValueError, 'prefix.*uptime'):
            verify_sensor_prefixes(p, read)

    def test_units_usage_layout_and_table_schema_are_strict(self):
        for field, value in (('event_type', 12), ('coordinate_fraction_bits', 0),
                              ('sample_slot', 0), ('primary_usage', True)):
            p = self.profile(); p['layout'][field] = value
            with self.assertRaisesRegex(ValueError, 'layout'):
                validate_sensor_bindings(p)
        p = self.profile(); p['missing_boundaries'] = []
        with self.assertRaisesRegex(ValueError, 'boundaries'):
            validate_sensor_bindings(p)
        table = json.loads(TABLE.read_text()); table['version'] = True
        with tempfile.TemporaryDirectory(prefix='applehv-sensor-binding-') as d:
            path = Path(d) / 'table.json'; path.write_text(json.dumps(table))
            with self.assertRaisesRegex(ValueError, 'binding table'):
                select_sensor_bindings(CONTRACTS['7E18'].kernel_sha256,
                                       table_path=path)

    def test_private_header_gates_publication_and_both_instance_tables(self):
        profile, memory, read = self.synthetic_fixture()
        header = emit_sensor_header(profile, read)
        self.assertIn('#define AHV_SENSOR_NATIVE_PROVIDER_READY 0\n', header)
        for symbol, layout, macro in (
                ('accelerometer_vtable', 'vtable_bytes', 'VTABLE_CRC32'),
                ('parent_vtable', 'parent_vtable_bytes', 'PARENT_VTABLE_CRC32')):
            table = int(profile['symbols'][symbol]['address'], 16)
            expected = zlib.crc32(read(table, profile['layout'][layout]))
            self.assertIn(f'#define AHV_SENSOR_{macro} {expected:#x}u', header)
        parent = int(profile['symbols']['parent_vtable']['address'], 16)
        memory[parent + profile['layout']['parent_get_workloop_slot']] ^= 1
        with self.assertRaisesRegex(ValueError, 'parent method.*workloop'):
            emit_sensor_header(profile, read)

    def test_runtime_crc_ranges_survive_constructors_and_exclude_pointer_slots(self):
        profile, memory, read = self.synthetic_fixture()
        header = emit_sensor_header(profile, read)
        array = re.search(r' sensor_guards\[\] = \{(.*?)\n\};', header, re.S).group(1)
        guards = [(int(address, 16), int(size), int(crc, 16))
                  for address, size, crc in re.findall(
                      r'\{(0x[0-9a-f]+)u, ([0-9]+)u, (0x[0-9a-f]+)u\}', array)]
        self.assertEqual(len(guards), len(profile['symbols']) - len(METACLASS_OBJECTS))
        for name, target in METACLASS_OBJECTS.items():
            pointer = int(profile['symbols'][name]['address'], 16)
            self.assertIn(f'#define AHV_SENSOR_{name.upper()}_OBJECT {target:#x}u', header)
            for address, size, _ in guards:
                self.assertFalse(address < pointer + 4 and pointer < address + size)
                self.assertFalse(address < target + 72 and target < address + size)
            # Constructor initializes zero-fill object, then ordinary lifetime
            # bookkeeping changes its fields. Neither is an immutable prefix.
            vptr = int(profile['symbols'][name + '_vtable']['address'], 16)
            for offset in range(72):
                memory[target + offset] = (offset * 17) & 255
            for offset, byte in enumerate(vptr.to_bytes(4, 'little')):
                memory[target + offset] = byte
        for address, size, expected in guards:
            self.assertEqual(zlib.crc32(read(address, size)), expected)
        # A changed immutable meta-vtable still fails, despite valid live vptrs.
        table = int(profile['symbols']['dictionary_meta_vtable']['address'], 16)
        memory[table] ^= 1
        self.assertTrue(any(zlib.crc32(read(address, size)) != expected
                            for address, size, expected in guards))

    def test_diagnostic_runtime_guards_work_without_kext_or_metaclass_memory(self):
        profile, memory, read = self.synthetic_fixture()
        header = emit_sensor_header(profile, read)
        array = re.search(r' sensor_diagnostic_guards\[\] = \{(.*?)\n\};',
                          header, re.S).group(1)
        guards = [(int(address, 16), int(size), int(crc, 16))
                  for address, size, crc in re.findall(
                      r'\{(0x[0-9a-f]+)u, ([0-9]+)u, (0x[0-9a-f]+)u\}', array)]
        expected_addresses = {int(profile['symbols'][name]['address'], 16) & ~1
                              for name in DIAGNOSTIC_ANCHORS}
        self.assertEqual({address for address, _, _ in guards}, expected_addresses)
        # The strict pre-kext execution model exposes only these main-kernel
        # code ranges. A data/table/object read is an explicit test failure.
        permitted = {address + offset for address, size, _ in guards
                     for offset in range(size)}
        for address in list(memory):
            if address not in permitted:
                del memory[address]
        for address, size, expected in guards:
            self.assertEqual(zlib.crc32(read(address, size)), expected)
        first = guards[0][0]; memory[first] ^= 1
        self.assertNotEqual(zlib.crc32(read(first, guards[0][1])), guards[0][2])

    def test_metaclass_pointer_identity_is_checked_on_original_not_zero_fill(self):
        profile, memory, read = self.synthetic_fixture()
        name = 'dictionary_meta'; address = int(profile['symbols'][name]['address'], 16)
        # Recomputed prefix alone cannot authorize another metadata target.
        memory[address] ^= 4
        profile['symbols'][name]['prefix_sha256'] = hashlib.sha256(read(address, 16)).hexdigest()
        with self.assertRaisesRegex(ValueError, 'metaclass pointer.*dictionary_meta'):
            emit_sensor_header(profile, read)


if __name__ == '__main__':
    unittest.main()
