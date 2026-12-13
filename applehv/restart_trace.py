"""Exact-build original BSD shutdown trace; new host files only."""
import hashlib
import json
from pathlib import Path
import subprocess
import zlib

from applehv.kernel_entry import CONTRACTS
from applehv.native_bindings import select_bindings, TABLE as NATIVE_TABLE
from applehv.sensor_build import _reader
from scripts.build_pinephone_xnu_timed_reboot import thumb_bl

ROOT = Path(__file__).resolve().parents[1]
TABLE = ROOT / 'specs/guest/restart-trace-bindings.json'
SOURCE = ROOT / 'platform/native/pinephone-xnu-restart/trace.c'
WATCHDOG_SOURCE = ROOT / 'platform/native/pinephone-xnu-a53-lifecycle/reset_watchdog.c'
WATCHDOG_HEADER = WATCHDOG_SOURCE.with_suffix('.h')
BASE, LIMIT = 0xc07dc000, 0xc07e0000


def _sha(blob):
    return hashlib.sha256(blob).hexdigest()


def guard_mapping_bindings(symbols):
    """Retain the callable instruction state already proven by native input."""
    binding = select_bindings(CONTRACTS['7E18'].kernel_sha256, '7E18')['input']['symbols']
    actual = {s['name']: s['target'] for s in symbols}
    for name in ('map_io', 'map_device'):
        if actual.get(name) != int(binding[name]['address'], 16):
            raise ValueError('Restart mapping callable differs: ' + name)


def guard_calls(kernel, symbols, original_read):
    """Check every call before returning any proposed rebinding."""
    if not 0 < len(kernel) <= BASE - 0xc0000000:
        raise ValueError('Trace overlaps the flat kernel')
    sites = []
    for s in symbols:
        target = s['target']
        if _sha(original_read(target & ~1, 16)) != s['prefix_sha256']:
            raise ValueError('Restart callee prefix differs: ' + s['name'])
        for site in s['sites']:
            offset = site - 0xc0000000
            old = thumb_bl(site, target)
            if kernel[offset:offset + 4] != old or original_read(site, 4) != old:
                raise ValueError('Restart callsite differs: ' + s['name'])
            if site in sites:
                raise ValueError('Duplicate restart callsite')
            sites.append(site)
    return sites


def guard_native(policy, storage, spec):
    """Only the original pinned native modules may receive diagnostic wrappers."""
    for name, blob in (('policy', policy), ('storage', storage)):
        image = spec['images'][name]
        if len(blob) != image['bytes'] or _sha(blob) != image['sha256']:
            raise ValueError('Restart native image differs: ' + name)
    for symbol in spec['symbols']:
        image = symbol['image']
        blob = {'policy': policy, 'storage': storage}[image]
        offset = (symbol['address'] & ~1) - spec['images'][image]['base']
        if offset < 0 or _sha(blob[offset:offset + 16]) != symbol['prefix_sha256']:
            raise ValueError('Restart native prefix differs: ' + symbol['name'])


def build_trace(original_kernel, flat_kernel, output, trigger_polls=300,
                restart_mode='launchd', *, native_policy=None, native_storage=None,
                normal_profile=False, ordinary_selector=False):
    original_kernel, flat_kernel, output = map(Path, (original_kernel, flat_kernel, output))
    original, kernel = original_kernel.read_bytes(), flat_kernel.read_bytes()
    if _sha(original) != CONTRACTS['7E18'].kernel_sha256:
        raise ValueError('Restart trace requires the exact original 7E18 kernel')
    if type(trigger_polls) is not int or not 300 <= trigger_polls <= 30000:
        raise ValueError('Invalid explicit diagnostic restart poll')
    if type(normal_profile) is not bool or normal_profile and restart_mode != 'launchd':
        raise ValueError('Normal final reset has no diagnostic restart caller')
    if type(ordinary_selector) is not bool or ordinary_selector and restart_mode != 'launchd':
        raise ValueError('Ordinary selector requires the single launchd shutdown caller')
    ordinary_selector = ordinary_selector or normal_profile
    if restart_mode not in ('launchd', 'kernel-boot-reproduction'):
        raise ValueError('Unknown restart caller mode')
    p = json.loads(TABLE.read_text())
    if (p['version'] != 1 or p['build'] != '7E18' or
            p['kernel_sha256'] != _sha(original) or
            (p['base'], p['limit']) != (BASE, LIMIT)):
        raise ValueError('Restart binding identity differs')
    guard_mapping_bindings(p['symbols'])
    guard_calls(kernel, p['symbols'], _reader(original))
    if (native_policy is None) != (native_storage is None):
        raise ValueError('Both native restart modules are required')
    native = None
    if native_policy is not None:
        native = (Path(native_policy).read_bytes(), Path(native_storage).read_bytes())
        guard_native(*native, p['native'])
    if ordinary_selector and native is None:
        raise ValueError('Ordinary selector reset requires both guarded native modules')
    output.mkdir(parents=True, exist_ok=False)
    symbols = {s['name']: s['target'] for s in p['symbols']}
    wrappers = [s for s in p['symbols'] if s['sites'] and s['name'] != 'delay']
    header = ''.join(f'#define AHV_RESTART_{n.upper()} {v:#x}u\n'
                     for n, v in symbols.items())
    header += '#define AHV_RESTART_WRAPPERS \\\n' + ' \\\n'.join(
        f'WRAP({s["name"]},AHV_RESTART_{s["name"].upper()})' for s in wrappers) + '\n'
    if native is not None:
        header += '#define AHV_RESTART_NATIVE_TRACE 1\n'
        for s in p['native']['symbols']:
            header += f'#define AHV_RESTART_NATIVE_{s["name"].upper()} {s["address"]:#x}u\n'
        header += f'#define AHV_RESTART_NATIVE_STATE {p["native"]["state"]:#x}u\n'
        if ordinary_selector:
            header += '#define AHV_RESTART_NORMAL_SELECTOR 1\n'
    (output / 'restart_abi.h').write_text(header)
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-mthumb',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic', '-fno-unwind-tables',
             '-Os', '-Wall', '-Wextra', '-Werror', '-I', str(output)]
    if restart_mode == 'kernel-boot-reproduction':
        flags.append('-DAHV_RESTART_KERNEL_BOOT_REPRO=1')
    obj = output / 'trace.o'
    subprocess.run(['clang', *flags, '-c', str(SOURCE), '-o', str(obj)],
                   check=True, capture_output=True, text=True)
    watchdog_obj = output / 'reset_watchdog.o'
    subprocess.run(['clang', *flags, '-c', str(WATCHDOG_SOURCE), '-o', str(watchdog_obj)],
                   check=True, capture_output=True, text=True)
    script = output / 'trace.ld'
    script.write_text(f'SECTIONS {{ . = {BASE:#x}; .text : {{ *(.text*) *(.rodata*) '
                      '*(.data*) *(.bss*) *(COMMON) } . = ALIGN(4); trace_end = .; '
                      '/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n'
                      f'ASSERT(trace_end <= {LIMIT:#x}, "trace overflow")\n')
    elf, binary = output / 'trace.elf', output / 'trace.bin'
    subprocess.run(['ld.lld', '-T', str(script), '--entry=ahv_restart_request',
                    str(obj), str(watchdog_obj), '-o', str(elf)], check=True, capture_output=True, text=True)
    undefined = subprocess.check_output(['llvm-nm', '--undefined-only', str(elf)], text=True)
    if undefined.strip():
        raise ValueError('Trace has undefined symbols')
    linked = {}
    for line in subprocess.check_output(['llvm-nm', '-an', str(elf)], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1] in 'TtRrDdBb':
            linked[fields[2]] = int(fields[0], 16)
    subprocess.run(['llvm-objcopy', '-O', 'binary', str(elf), str(binary)], check=True)
    size = linked['trace_end'] - BASE
    blob = binary.read_bytes()
    if not 0 < len(blob) <= size <= LIMIT - BASE:
        raise ValueError('Invalid trace module size')
    blob += bytes(size - len(blob))
    binary.write_bytes(blob)
    patched, changes = bytearray(kernel), []
    for s in p['symbols']:
        for site in s['sites']:
            if normal_profile:
                continue
            target = linked['ahv_restart_' + s['name']] | 1
            offset = site - 0xc0000000
            patched[offset:offset + 4] = thumb_bl(site, target)
            changes.append(dict(site=site, target=target, callee=s['target'], stage=s['name']))
    (output / 'kernel.bin').write_bytes(patched)
    plan = dict(version=1, build='7E18', kernel_sha256=_sha(original),
                base=BASE, limit=LIMIT, bytes=size, crc32=zlib.crc32(blob),
                path=str(binary.resolve()), sha256=_sha(blob),
                entry=linked['ahv_restart_prepare_watchdog' if normal_profile else
                             'ahv_restart_request'] | 1,
                trigger_polls=0 if normal_profile else trigger_polls,
                restart_mode='final-reset-only' if normal_profile else restart_mode,
                normal_profile=normal_profile, watchdog_enabled=False, hardware_executed=False,
                ordinary_selector=ordinary_selector,
                final_reset_watchdog=native is not None, final_reset_timeout_ms=2000,
                input_kernel_sha256=_sha(kernel), output_kernel_sha256=_sha(patched),
                sources={str(SOURCE.relative_to(ROOT)): _sha(SOURCE.read_bytes()),
                         str(TABLE.relative_to(ROOT)): _sha(TABLE.read_bytes())}, changes=changes)
    if native is not None:
        plan['sources'][str(WATCHDOG_SOURCE.relative_to(ROOT))]=_sha(WATCHDOG_SOURCE.read_bytes())
        plan['sources'][str(WATCHDOG_HEADER.relative_to(ROOT))]=_sha(WATCHDOG_HEADER.read_bytes())
        plan['sources'][str(NATIVE_TABLE.relative_to(ROOT))]=_sha(NATIVE_TABLE.read_bytes())
        policy = bytearray(native[0])
        edits = []
        for s in p['native']['symbols']:
            if s['name'] not in ('drain', 'request'):
                continue
            offset = s['address'] - p['native']['images']['policy']['base']
            target = linked['ahv_restart_native_' + s['name']] | 1
            # Original ARM entry tail-dispatch; the load interworks to Thumb.
            policy[offset:offset + 8] = bytes.fromhex('04f01fe5') + target.to_bytes(4, 'little')
            edits.append(dict(address=s['address'], target=target, stage=s['name']))
        path = output / 'policy.bin'
        path.write_bytes(policy)
        plan['native_policy'] = dict(path=str(path.resolve()), bytes=len(policy),
                                     sha256=_sha(policy), input_sha256=_sha(native[0]),
                                     storage_sha256=_sha(native[1]), changes=edits)
    validate_plan(plan)
    (output / 'plan.json').write_text(json.dumps(plan, indent=2) + '\n')
    return plan


def validate_plan(p):
    if (p.get('version') != 1 or p.get('build') != '7E18' or
            p.get('kernel_sha256') != CONTRACTS['7E18'].kernel_sha256 or
            (p.get('base'), p.get('limit')) != (BASE, LIMIT) or
            type(p.get('normal_profile')) is not bool or p.get('watchdog_enabled') is not False or
            p.get('hardware_executed') is not False):
        raise ValueError('Unreviewed restart trace plan')
    normal = p['normal_profile']
    ordinary = p.get('ordinary_selector', normal)
    if (type(ordinary) is not bool or normal and not ordinary or
            ordinary and ('native_policy' not in p or
                          p.get('restart_mode') not in ('launchd', 'final-reset-only'))):
        raise ValueError('Unreviewed ordinary selector reset plan')
    if normal and (p.get('restart_mode') != 'final-reset-only' or
                   p.get('trigger_polls') != 0 or 'native_policy' not in p or
                   p.get('changes') != [] or
                   p.get('input_kernel_sha256') != p.get('output_kernel_sha256')):
        raise ValueError('Unreviewed normal final reset plan')
    if not normal and p.get('restart_mode') not in ('launchd', 'kernel-boot-reproduction'):
        raise ValueError('Unknown restart caller mode')
    for k in ('base', 'limit', 'bytes', 'crc32', 'entry', 'trigger_polls'):
        if type(p.get(k)) is not int:
            raise ValueError('Invalid restart plan integer')
    if (not 0 < p['bytes'] <= LIMIT - BASE or not p['entry'] & 1 or
            not BASE <= (p['entry'] & ~1) < BASE + p['bytes'] or
            (not normal and not 300 <= p['trigger_polls'] <= 30000)):
        raise ValueError('Invalid restart entry or poll')
    path = Path(p['path'])
    if path.is_symlink() or path.stat().st_size != p['bytes']:
        raise ValueError('Restart trace payload size differs')
    b = path.read_bytes()
    if _sha(b) != p['sha256'] or zlib.crc32(b) != p['crc32']:
        raise ValueError('Restart trace payload hash differs')
    if 'native_policy' in p:
        if p.get('final_reset_watchdog') is not True or p.get('final_reset_timeout_ms') != 2000:
            raise ValueError('Native restart requires the final reset safety net')
        n = p['native_policy']; path = Path(n['path'])
        if (path.is_symlink() or path.stat().st_size != n['bytes'] or
                _sha(path.read_bytes()) != n['sha256']):
            raise ValueError('Restart native policy output differs')
    return p


def input_header(p):
    p = validate_plan(p)
    if p['normal_profile']:
        return (''.join(f'#define AHV_FINAL_RESET_{k.upper()} {p[k]:#x}u\n'
                        for k in ('base', 'bytes', 'crc32')) +
                f'#define AHV_FINAL_RESET_PREPARE {p["entry"]:#x}u\n')
    return ''.join(f'#define AHV_RESTART_TRACE_{k.upper()} {p[k]:#x}u\n'
                   for k in ('base', 'bytes', 'crc32', 'entry', 'trigger_polls'))
