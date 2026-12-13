"""Exact-profile selection and rejection tests with synthetic kernel words."""
from copy import deepcopy
import unittest

from applehv.display_bindings import (
    emit_display_header, emit_display_layout, validate_display_bindings,
    verify_display_method_slots,
)
from applehv.native_bindings import select_bindings


HASHES = (
    '82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f',
    'f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9',
)


class DisplayBindingsTest(unittest.TestCase):
    def test_profiles_preserve_distinct_surface_and_method_contracts(self):
        old, new = (select_bindings(digest) for digest in HASHES)
        for profile in (old, new):
            binding = validate_display_bindings(profile)
            self.assertEqual(binding['version'], 1)
            header = emit_display_header(profile)
            self.assertIn('AHV_DISPLAY_LAYOUT', header)
            self.assertIn('AHV_DISPLAY_SLOT_RELEASE', header)
        self.assertEqual(old['display']['layout']['surface_width'], 0x38)
        self.assertEqual(new['display']['layout']['surface_width'], 0x58)
        self.assertNotIn('validate_memory', old['display']['methods'])
        self.assertIn('validate_memory', new['display']['methods'])
        self.assertIn('#define AHV_DISPLAY_USES_IOSURFACE 0', emit_display_header(old))
        self.assertIn('#define AHV_DISPLAY_USES_IOSURFACE 1', emit_display_header(new))

    def test_every_original_method_is_guarded_and_corruption_is_rejected(self):
        for digest in HASHES:
            profile = select_bindings(digest)
            binding = profile['display']
            table = int(binding['symbols']['display_vtable']['address'], 16)
            words = {table + record['slot']: int(record['original']['address'], 16)
                     for record in binding['methods'].values()}
            checked = verify_display_method_slots(profile, words.__getitem__)
            self.assertEqual(set(checked.values()), set(words))
            for name, address in checked.items():
                with self.subTest(build=profile['build'], method=name):
                    corrupted = dict(words)
                    corrupted[address] ^= 4
                    with self.assertRaisesRegex(ValueError, 'method mismatch'):
                        verify_display_method_slots(profile, corrupted.__getitem__)

    def test_rejects_byte_word_and_multiword_overlap_and_span_overflow(self):
        cases = (
            ('surface_allocated', 0x24),
            ('surface_width', 0x24),
            ('frame_times', 0x17c),
            ('previous_surface', 0x174),
            ('setup_source_rect', 0x16c),
            ('frame_times', 0xffc),
        )
        for field, offset in cases:
            with self.subTest(field=field):
                profile = deepcopy(select_bindings(HASHES[1]))
                profile['display']['layout'][field] = offset
                with self.assertRaisesRegex(ValueError, 'overlap or exceed'):
                    validate_display_bindings(profile)

    def test_rejects_incomplete_layout_slot_or_wrong_instruction_state(self):
        for change in ('layout', 'slot', 'state', 'method', 'property'):
            with self.subTest(change=change):
                profile = deepcopy(select_bindings(HASHES[1]))
                binding = profile['display']
                if change == 'layout':
                    del binding['layout']['surface_descriptor']
                elif change == 'slot':
                    binding['slots']['release'] = 3
                elif change == 'state':
                    binding['symbols']['timer_create']['state'] = 'arm'
                elif change == 'method':
                    binding['methods']['setup']['slot'] = binding['methods']['start']['slot']
                else:
                    binding['layout']['global_surface_property'] = 'unknown'
                with self.assertRaises(ValueError):
                    validate_display_bindings(profile)

    def test_rejects_generated_c_identifier_injection(self):
        profile = select_bindings(HASHES[1])
        with self.assertRaisesRegex(ValueError, 'C identifier'):
            emit_display_layout(profile, 'layout; injected')
