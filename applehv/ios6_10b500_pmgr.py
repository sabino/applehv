"""Exact-10B500 partial CPU-policy frontend; no physical profile integration."""
import struct

from applehv import ios6_10b500_qemu as base

CODE_VIRTUAL = 0x80788c64
CODE_BYTES = 5188
CODE_SHA256 = '284ae583aae51cb1b926ca6bcc3b8c3cc68a5a1b3151264df3a283b10ff9f7bc'
VTABLE_VIRTUAL = 0x8078dbd8
VTABLE_BYTES = 1104
VTABLE_SHA256 = '5fce9a34cd0e232a14a24664341053889f331e7ec8e7affdba48f8a070442b0d'
DATA_VIRTUAL = base.MODULE_VIRTUAL + 0x1000
BINDINGS = {
    'xnu_base_start': 0x802463e1,
    'xnu_base_stop': 0x802463e5,
    'xnu_base_free': 0x802463e9,
    'xnu_safe_cast': 0x8022133d,
    'xnu_idle_allocate': 0x804b54a5,
    'xnu_register_function': 0x804ac6b1,
    'xnu_register_service': 0x80246835,
    'xnu_remove_property': 0x802437e1,
    'xnu_log': 0x8027c019,
    'xnu_panic': 0x80017c11,
    'xnu_original_vtable': VTABLE_VIRTUAL,
    'xnu_osdata_meta': 0x8033ee9c,
    'xnu_ossymbol_meta': 0x8033efe0,
    'xnu_ioregentry_meta': 0x8033f088,
    'xnu_creation_symbol': 0x804d205c,
}
NATIVE_FUNCTIONS = ('ios6_pmgr_entry', 'ios6_pmgr_start', 'stop', 'free_owner',
                    'destruct', 'delete_owner', 'platform_function', 'cpu_setup',
                    'notify', 'query', 'unexpected')


def stage_adapter(staged, symbols, code):
    """Change only reviewed PMGR methods after the whole-kernel entry guard.

    Vtables/constructors/meta/destructors remain original firmware. Native code
    creates its own closed table at runtime in the existing XN data reserve.
    """
    start = CODE_VIRTUAL - base.VIRTUAL_BASE
    table = VTABLE_VIRTUAL - base.VIRTUAL_BASE
    if (len(staged) < table + VTABLE_BYTES or
            base.sha256(staged[start:start + CODE_BYTES]) != CODE_SHA256 or
            base.sha256(staged[table:table + VTABLE_BYTES]) != VTABLE_SHA256):
        raise ValueError('Unexpected exact-10B500 PMGR code/vtable')
    if not 4 <= len(code) <= CODE_BYTES or len(code) % 2:
        raise ValueError('PMGR code must fit its halfword-aligned executable span')
    if symbols.get('ios6_pmgr_entry') != CODE_VIRTUAL:
        raise ValueError('PMGR entry must begin at the original start')
    for name in NATIVE_FUNCTIONS:
        address = symbols.get(name, 0) & ~1
        if not CODE_VIRTUAL <= address < CODE_VIRTUAL + len(code):
            raise ValueError('PMGR frontend escapes executable footprint: ' + name)
    if symbols.get('ctx') != DATA_VIRTUAL:
        raise ValueError('PMGR context must use its nonoverlapping XN data slot')
    if not DATA_VIRTUAL < symbols.get('pmgr_data_end', 0) <= base.MODULE_VIRTUAL + base.MODULE_BYTES:
        raise ValueError('PMGR data escapes the existing reserve')
    replacement = code + struct.pack('<H', 0xde00) * ((CODE_BYTES - len(code)) // 2)
    result = bytearray(staged)
    result[start:start + CODE_BYTES] = replacement
    return bytes(result), [{'kind': 'original_partial_pmgr_cpu_policy',
        'address': hex(CODE_VIRTUAL), 'bytes': CODE_BYTES,
        'original_sha256': CODE_SHA256, 'replacement_sha256': base.sha256(replacement),
        'hardware_management_admitted': [], 'clock_rates_supplied': False,
        'extra_wfi': False, 'extra_policy_deadline': False}]
