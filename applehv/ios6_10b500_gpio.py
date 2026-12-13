"""Guarded original GPIO publication candidate, isolated from accepted builds."""
import struct

from applehv import ios6_10b500_qemu as base

CODE_VIRTUAL = 0x8078804c
CODE_BYTES = 0x77c  # Ends before the unchanged GPIOFunction constructor.
CODE_SHA256 = '00d946e52cdd2b5ef608c92a917cdaa6cae9f22b72c04c8765eb69f00710176a'
VTABLE_VIRTUAL = 0x8078d758
VTABLE_BYTES = 900
VTABLE_SHA256 = '6f91d93e03e0023256fb03e75b306f09bc78d791de49f7c80b4f5677222394c5'
DATA_VIRTUAL = base.MODULE_VIRTUAL + 0x400
BINDINGS = {
    'xnu_io_map': 0x8008874d,
    'xnu_base_start': 0x802463e1,
    'xnu_base_stop': 0x802463e5,
    'xnu_base_free': 0x802463e9,
    'xnu_safe_cast': 0x8022133d,
    'xnu_lock': 0x800811d0,  # These lock functions are ARM, not Thumb.
    'xnu_unlock': 0x80081380,
    'xnu_dict_get': 0x80224dc1,
    'xnu_dict_remove': 0x80224ca1,
    'xnu_get_platform': 0x80247179,
    'xnu_register_controller': 0x80264249,
    'xnu_register_service': 0x80246835,
    'xnu_remove_property': 0x802437e1,
    'xnu_register_function': 0x804ac6b1,
    'xnu_log': 0x8027c019,
    'xnu_panic': 0x80017c11,
    'xnu_original_vtable': VTABLE_VIRTUAL,
    'xnu_controller_registry': 0x8031f1fc,
    'xnu_osdata_meta': 0x8033ee9c,
    'xnu_ossymbol_meta': 0x8033efe0,
    'xnu_creation_symbol': 0x804d205c,
}


def stage_adapter(staged, symbols, code):
    """Replace only the reviewed unused GPIO method range after exact guards.

    The caller must first enforce the original whole-kernel SHA with stage_kernel.
    This second guard applies to the still-original range after UART/timer edits.
    No vtable or constructor firmware bytes are modified by the stager.
    """
    start = CODE_VIRTUAL - base.VIRTUAL_BASE
    table = VTABLE_VIRTUAL - base.VIRTUAL_BASE
    if (start < 0 or len(staged) < table + VTABLE_BYTES or
            base.sha256(staged[start:start + CODE_BYTES]) != CODE_SHA256 or
            base.sha256(staged[table:table + VTABLE_BYTES]) != VTABLE_SHA256):
        raise ValueError('Unexpected exact-10B500 GPIO code/vtable')
    if not 4 <= len(code) <= CODE_BYTES:
        raise ValueError('GPIO adapter exceeds the reviewed method footprint')
    if symbols.get('ios6_gpio_entry') != CODE_VIRTUAL:
        raise ValueError('GPIO entry must begin at the original start')
    for name in ('ios6_gpio_start',):
        address = symbols.get(name, 0)
        if not CODE_VIRTUAL <= address < CODE_VIRTUAL + len(code):
            raise ValueError('GPIO function escapes its original code slot')
    data_end = symbols.get('gpio_data_end', 0)
    if not DATA_VIRTUAL <= data_end <= base.MODULE_VIRTUAL + base.MODULE_BYTES:
        raise ValueError('GPIO data escapes its reserved non-overlapping slot')
    # A missing override must fail deliberately rather than execute stale bytes.
    replacement = code + struct.pack('<H', 0xde00) * ((CODE_BYTES - len(code)) // 2)
    if len(replacement) != CODE_BYTES:
        raise ValueError('Thumb code must be halfword aligned')
    result = bytearray(staged)
    result[start:start + CODE_BYTES] = replacement
    return bytes(result), [{'kind': 'original_gpio_publication_adapter',
        'address': hex(CODE_VIRTUAL), 'bytes': CODE_BYTES,
        'original_sha256': CODE_SHA256, 'replacement_sha256': base.sha256(replacement),
        'legacy_client_map': [], 'eint_supported': False}]
