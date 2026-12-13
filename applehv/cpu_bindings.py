"""Validate reviewed CPU ABI facts without reading or producing firmware."""
import re

from applehv.kernel_entry import CONTRACTS

CPU_SYMBOLS = frozenset((
    '__start', '_arm_init', '_arm_vm_init', '_ExceptionLowVectorsBase',
    '_ResetHandler', '_Reset_low_ppmr', '_ppmr_reg', '_start_cpu',
    '_resume_idle_cpu', '_arm_init_cpu', '_arm_init_idle_cpu', '_cpu_sleep',
    '_cpu_idle', '_clean_mmu_dcache', '_clean_mmu_dcache_idle',
    '_cleanflush_mmu_dcache', '_clean_mmu_dcache_region',
    '_cleanflush_mmu_dcache_region', '_invalidate_mmu_dcache_region',
    '_flush_mmu_tlb', '_flush_mmu_tlb_entry', '_flush_mmu_tlb_asid',
    '_set_mmu_ttb', '_set_mmu_ttb_alternate', '_set_mmu_control',
    '_PEHaltRestart', '_PE_cpu_machine_quiesce', '_sleep_enable',
    '_reboot_start', '_reset_jmp'))
DATA_SYMBOLS = frozenset(('_ResetHandler', '_Reset_low_ppmr', '_ppmr_reg', '_sleep_enable'))
THUMB_SYMBOLS = frozenset(('_arm_vm_init', '_PEHaltRestart', '_PE_cpu_machine_quiesce'))
OPTIONAL_SYMBOLS = frozenset(('_clean_mmu_dcache_idle', '_set_mmu_ttb_alternate',
                              '_sleep_enable', '_reset_jmp'))
SITE_LENGTHS = {'ppmr_capture': 4, 'ppmr_restore': 4, 'entry_cache_loop': 32,
                'entry_translation_begin': 4, 'entry_sctlr_write': 4, 'after_vm': 4}
POLICY = 'cold-entry-one-cpu-native-idle-drained-reset-no-legacy-resume'
THREAD_ABIS = {
    '4A102': {'source': 'r9', 'offset': 0x2a0, 'idle_callback_offset': 0x8c},
    '7E18': {'source': 'tpidrprw', 'offset': 0x338, 'idle_callback_offset': 0x8c},
}


def _address(record, name, data=False):
    if set(record) != {'address', 'state'}:
        raise ValueError(f'Incomplete CPU symbol: {name}')
    if not isinstance(record['address'], str) or not re.fullmatch(
            r'0x[0-9a-f]{8}', record['address']):
        raise ValueError(f'Malformed CPU address: {name}')
    value, state = int(record['address'], 16), record['state']
    valid = (state == 'data' and value % 4 == 0) if data else (
        (state == 'arm' and value % 4 == 0) or (state == 'thumb' and value & 1))
    if not valid or not 0xc0000000 <= value < 0xe0000000:
        raise ValueError(f'Invalid CPU address or instruction state: {name}')
    return value


def validate_cpu_bindings(profile):
    """Return CPU records only after checking complete policy and ABI bounds.

    select_bindings performs the separate exact whole-input hash selection.
    A site hash guards its original bytes; this module never supplies those
    bytes or generates replacements. Execution evidence remains per candidate.
    """
    cpu = profile.get('cpu_lifecycle')
    if not isinstance(cpu, dict) or set(cpu) != {
            'version', 'policy', 'symbols', 'sites', 'thread_cpu_data'}:
        raise ValueError('Incomplete or unknown CPU lifecycle binding')
    if type(cpu['version']) is not int or cpu['version'] != 1 or cpu['policy'] != POLICY:
        raise ValueError('Unsupported CPU lifecycle policy')
    matches = [contract for contract in CONTRACTS.values()
               if contract.kernel_sha256 == profile.get('kernel_sha256') and
               profile.get('build', contract.build) == contract.build]
    if len(matches) != 1:
        raise ValueError('CPU ABI requires an exact reviewed kernel build')
    contract = matches[0]
    if set(cpu['symbols']) != CPU_SYMBOLS or set(cpu['sites']) != set(SITE_LENGTHS):
        raise ValueError('Incomplete or unknown CPU ABI fact')
    addresses = {}
    for name, record in cpu['symbols'].items():
        if record == {'state': 'absent'} and name in OPTIONAL_SYMBOLS:
            addresses[name] = None
        else:
            addresses[name] = _address(record, name, name in DATA_SYMBOLS)
            expected = 'data' if name in DATA_SYMBOLS else (
                'thumb' if name in THUMB_SYMBOLS else 'arm')
            if record['state'] != expected:
                raise ValueError(f'Unexpected CPU entry instruction state: {name}')
    thread = cpu['thread_cpu_data']
    if contract.build not in THREAD_ABIS or thread != THREAD_ABIS[contract.build]:
        raise ValueError('Unsupported CPU-data access ABI')
    if any(type(thread[key]) is not int for key in ('offset', 'idle_callback_offset')):
        raise ValueError('CPU-data offsets must be integers')
    intervals = []
    for name, record in cpu['sites'].items():
        if set(record) != {'address', 'length', 'expected_bytes_sha256'}:
            raise ValueError(f'Incomplete CPU site guard: {name}')
        if (type(record['length']) is not int or record['length'] != SITE_LENGTHS[name] or
                not isinstance(record['expected_bytes_sha256'], str) or
                not re.fullmatch(r'[0-9a-f]{64}', record['expected_bytes_sha256'])):
            raise ValueError(f'Invalid CPU site extent or hash: {name}')
        begin = _address({'address': record['address'], 'state': 'arm'}, name)
        intervals.append((begin, begin + record['length']))
    intervals.sort()
    if any(left[1] > right[0] for left, right in zip(intervals, intervals[1:])):
        raise ValueError('CPU site guards overlap')
    low = addresses['_ExceptionLowVectorsBase']
    if (addresses['_ResetHandler'] != low + 0x20 or
            addresses['_Reset_low_ppmr'] != low + 0x30 or
            int(cpu['sites']['ppmr_restore']['address'], 16) != low + 0x50):
        raise ValueError('Inconsistent low-reset ABI')
    start = addresses['__start']
    if (start != contract.entry_virtual or addresses['_arm_init'] != contract.arm_init_virtual or
            addresses['_arm_vm_init'] != (contract.arm_vm_init_virtual | 1)):
        raise ValueError('CPU entry symbols disagree with the selected kernel build')
    if not all(start <= int(cpu['sites'][site]['address'], 16) < start + 0x200
               for site in ('entry_cache_loop', 'entry_translation_begin', 'entry_sctlr_write')):
        raise ValueError('Initial CPU transition lies outside the entry span')
    return cpu


def cpu_addresses(profile):
    """Return validated integer addresses; absent build-specific entries are None."""
    cpu = validate_cpu_bindings(profile)
    return {name: (None if record['state'] == 'absent' else int(record['address'], 16))
            for name, record in cpu['symbols'].items()}
