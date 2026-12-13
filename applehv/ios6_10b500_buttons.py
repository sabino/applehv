"""Exact original two-input QEMU-only Buttons frontend; no physical profile."""
import struct
from applehv import ios6_10b500_qemu as base
from applehv import ios6_10b500_pmgr as pmgr

CODE_VIRTUAL = 0x80789300
CODE_BYTES = 0x8078a0a8 - CODE_VIRTUAL
DATA_VIRTUAL = 0x81002000
DATA_LIMIT = 0x81003000
ENTRY_VIRTUAL = 0x80988550
ENTRY_SHA256 = 'b3b2ef89eecebbc0476087fb982fe835e49582dbfbe7c32bd9fde5b752e4e71a'
VTABLE_VIRTUAL = 0x80989198
VTABLE_BYTES = 956
VTABLE_SHA256 = '5478a076ffbf5a01d1b496bd6c89cecf0cc650fa2f62d7ffdc0d3ba491a9e348'
HID_VIRTUAL = 0x80988ae8
HID_BYTES = 380
HID_SHA256 = '5cf92d53ffdd5c1f0f4474b69d2777efaf2febe019e82b5122831d473b640da0'
PMGR_DORMANT_ENTRIES = (0x8078971c,0x8078977c,0x807899e8,0x80789bd0,
    0x80789d58,0x80789e00,0x80789e10,0x80789e40,0x80789ee0,0x80789ee4,
    0x80789f2c,0x8078a088,0x8078a090,0x8078a098,0x8078a0a0,0x80789e68)
PMGR_CODE_BYTES = 1646
PMGR_CODE_SHA256 = 'df64c7a9733e5b998f84e80f3d4d2076abf242236edaf2b2da21e500d1ad5db3'
BINDINGS = {
 'xnu_io_map': 0x8008874d, 'xnu_hid_handle_start': 0x8076b7dd,
 'xnu_hid_stop': 0x8076af61, 'xnu_buttons_original_free': 0x80988a31,
 'xnu_buttons_power_setup': 0x80988749,
 'xnu_hid_handle_open': 0x8076b741, 'xnu_hid_handle_close': 0x8076b789,
 'xnu_workloop': 0x80257fa1, 'xnu_timer': 0x8025a769,
 'xnu_add_source': 0x80258121, 'xnu_remove_source': 0x80258141,
 'xnu_close_gate': 0x80258415, 'xnu_open_gate': 0x8025840d,
 'xnu_timeout_us': 0x8025a8ed, 'xnu_cancel_timeout': 0x8025a7fd,
 'xnu_timer_enable': 0x8025a83d, 'xnu_release': 0x80222801,
 'xnu_buttons_update': 0x80988ae9, 'xnu_set_bytes': 0x8024393d,
 'xnu_log': 0x8027c019, 'xnu_panic': 0x80017c11,
 'xnu_buttons_vtable': VTABLE_VIRTUAL, 'xnu_buttons_names': 0x809895a0,
}
NATIVE_FUNCTIONS = ('ios6_buttons_entry', 'ios6_buttons_start', 'polling', 'delayed',
                    'cleanup', 'stop', 'free_owner', 'destruct', 'delete_owner',
                    'open_owner', 'close_owner', 'power', 'read_state', 'workloop')

def thumb_branch(source, target):
    distance = (target & ~1) - source - 4
    if source & 1 or distance & 1 or not -(1 << 24) <= distance < (1 << 24):
        raise ValueError('Unaligned or escaped Thumb B.W')
    imm = distance & 0x1ffffff
    sign, i1, i2 = (imm >> 24) & 1, (imm >> 23) & 1, (imm >> 22) & 1
    first = 0xf000 | (sign << 10) | ((imm >> 12) & 0x3ff)
    second = 0x9000 | (((~(i1 ^ sign)) & 1) << 13) | (((~(i2 ^ sign)) & 1) << 11) | ((imm >> 1) & 0x7ff)
    return struct.pack('<HH', first, second)

def stage_adapter(staged, symbols, code):
    """Requires the original kernel stage guard and byte-identical admitted PMGR.

    Reuses only the measured, already replaced PMGR executable padding. Data
    stays in the existing reserve without adding executable permission.
    """
    def region(address, size):
        off = address - base.VIRTUAL_BASE
        if off < 0 or off + size > len(staged):
            raise ValueError('Buttons guard escapes staged kernel')
        return staged[off:off+size]
    guards = ((ENTRY_VIRTUAL, 4, ENTRY_SHA256),
              (VTABLE_VIRTUAL, VTABLE_BYTES, VTABLE_SHA256),
              (HID_VIRTUAL, HID_BYTES, HID_SHA256),
              (pmgr.CODE_VIRTUAL, PMGR_CODE_BYTES, PMGR_CODE_SHA256))
    if any(base.sha256(region(a,n)) != h for a,n,h in guards):
        raise ValueError('Unexpected exact10B500 Buttons/accepted PMGR preimage')
    if region(CODE_VIRTUAL, CODE_BYTES) != struct.pack('<H',0xde00)*(CODE_BYTES//2):
        raise ValueError('Buttons requires the verified unused PMGR UDF padding')
    if not 4 <= len(code) <= CODE_BYTES or len(code)%2:
        raise ValueError('Buttons code exceeds measured executable padding')
    for entry in PMGR_DORMANT_ENTRIES:
        off = entry - CODE_VIRTUAL
        if off < len(code) and code[off:off+2] != struct.pack('<H',0xde00):
            raise ValueError('Dormant original PMGR entry must remain fail-closed UDF')
    for name in NATIVE_FUNCTIONS:
        if not CODE_VIRTUAL <= (symbols.get(name,0)&~1) < CODE_VIRTUAL+len(code):
            raise ValueError('Unbounded Buttons method: '+name)
    if (symbols.get('ctx') != DATA_VIRTUAL or
        not DATA_VIRTUAL < symbols.get('buttons_data_end',0) <= DATA_LIMIT or
        DATA_LIMIT > base.MODULE_VIRTUAL+base.MODULE_BYTES):
        raise ValueError('Buttons data escapes nonoverlapping existing XN reserve')
    out=bytearray(staged)
    start=CODE_VIRTUAL-base.VIRTUAL_BASE
    out[start:start+len(code)]=code
    entry=ENTRY_VIRTUAL-base.VIRTUAL_BASE
    out[entry:entry+4]=thumb_branch(ENTRY_VIRTUAL,symbols['ios6_buttons_entry'])
    return bytes(out),[{'kind':'original_two_virtual_input_buttons_frontend',
       'entry':hex(ENTRY_VIRTUAL),'entry_bytes':4,'address':hex(CODE_VIRTUAL),
       'bytes':len(code),'sha256':base.sha256(code),'inputs':['P','H'],
       'delivery':'normal software timers/workloop','physical_irq':False,
       'unknown_inputs':'rejected','original_hid_update_preserved':True,
       'accepted_pmgr_prefix_preserved':True,'new_execute_permission':False}]
