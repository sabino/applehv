"""Offline exact-input M68 Camera adoption; no phone or OS-image access."""
from pathlib import Path
import hashlib, json, shutil, subprocess, sys

R = Path(__file__).resolve().parents[2]
D = Path(__file__).resolve().parent
O = R / 'work/owner-feedback-20261005-001'
E = R / 'work/emmc-boot-20261006-001'
SHARED = Path('platform/native/pinephone-xnu-input')
OLD_SOURCE = O / 'camera-accepted-source'
OLD_MODULE = O / 'camera-manual-fresh2/module'
sys.path.insert(0, str(R))
from applehv.camera_manual_profile import replace_camera_payload

def sha(p):
    with Path(p).open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()

def record(p, j):
    Path(p).write_text(json.dumps(j, indent=2) + '\n')

def copy(p, q):
    q.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(['cp', '--reflink=always', str(p), str(q)], check=True)

OUT = D / 'm68-camera-adopt3'
assert not OUT.exists()
OUT.mkdir()
old_path = O / 'camera-manual-fresh2/report.json'
assert sha(old_path) == '57f1c744886d4aaa99fc590520dc4f47ed28d537d66d7537c89e281fdb2077b0'
old = json.loads(old_path.read_text())
for path, expected in old['source_sha256'].items():
    source = R / path if path.endswith('camera_manual_input.c') else OLD_SOURCE / path
    assert sha(source) == expected, path
for path, expected in old['additional_header_sha256'].items():
    assert sha(OLD_SOURCE / path) == expected, path

commands = []
def run(cmd):
    cmd = list(map(str, cmd)); commands.append(cmd)
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (OUT / f'command-{len(commands):03}.log').write_bytes(result.stdout)
    record(OUT / 'commands.json', commands)
    assert result.returncode == 0, result.stdout.decode(errors='replace')
    if cmd[0] == 'llvm-nm' and '-u' in cmd:
        assert not result.stdout.strip()
    return result.stdout

baseline = OUT / 'baseline'
baseline.mkdir()
copy(OLD_MODULE / 'module.ld', baseline / 'module.ld')
for command in old['commands']:
    run([arg.replace(str(OLD_MODULE), str(baseline)) for arg in command])
assert sha(baseline / 'camera.bin') == old['module_sha256'] == \
    '8cd20bd5afc618e09cfa827c56b98c8265992e903ee54079073bdd0b0c83eebc'
assert sha(baseline / 'accepted.bin') == '8b8d5c8f6a85ec6cfa0900b5626f020d2740ed01a3268dfccd2c11e112192409'

source = OUT / 'source'
shutil.copytree(OLD_SOURCE, source, copy_function=lambda a,b: (copy(Path(a), Path(b)), b)[1])
for name in ('camera_gate0.c', 'camera_gate0.h'):
    copy(R / SHARED / name, source / SHARED / name)
native = source / 'work/camera-app-20261001-001/camera_native_diag22.c'
text = native.read_text()
needle = 'ahv_camera_power_begin(&backend_power,&power_io,1)'
assert text.count(needle) == 1
text = text.replace(needle, 'ahv_camera_power_begin(&backend_power,&power_io,AHV_CAMERA_ADOPT_ANALOG)')
needle = 'int power_rc=ahv_camera_power_end(&backend_power);'
assert text.count(needle) == 1
text = text.replace(needle, 'int power_rc=ahv_camera_power_cleanup(&backend_power);')
needle = 'void __aeabi_memclr8(void *destination, size_t bytes)'
assert text.count(needle) == 1
text = text.replace(needle, 'void __aeabi_memclr(void *destination, size_t bytes)\n'
                    '{\n    __aeabi_memclr4(destination, bytes);\n}\n' + needle)
# Share the already accepted bounded CPU0 transfer exclusion with 7E18.
start = 'static int rsb_byte(uint8_t command, uint8_t reg, uint8_t *value)\n'
end = 'static volatile uint32_t *camera_page;'
current_native = (R / SHARED / 'camera_native.c').read_text()
assert text.count(start) == current_native.count(start) == 1
assert text.count(end) == current_native.count(end) == 1
text = text[:text.index(start)] + current_native[current_native.index(start):current_native.index(end)] + text[text.index(end):]
native.write_text(text)

module = OUT / 'module'
module.mkdir(); copy(OLD_MODULE / 'module.ld', module / 'module.ld')
for i in list(range(12)) + [16, 17, 18, 19, 20]:
    command = old['commands'][i]
    run([arg.replace(str(OLD_MODULE), str(module)).replace(str(OLD_SOURCE), str(source))
         for arg in command])
symbols = {parts[2]: '0x' + parts[0] for line in run(['llvm-nm', '-an', module / 'camera.elf']).decode().splitlines()
           if len(parts := line.split()) == 3}
assert 'ahv_ui_replay_event' not in symbols
new = dict(module_entry=symbols['ahv_camera_native_probe'],
           module_sha256=sha(module / 'camera.bin'), module_bytes=(module / 'camera.bin').stat().st_size,
           symbols=symbols, manual_input_only=True, ui_replay_linked=False)
assert new['module_bytes'] <= 32768
parent = E / 'm68ap-emmc-production1'
assert sha(parent / 'manifest.json') == '52508140dfae564157a1227dd0812bbb0c711dceefeb8536774428d56d6eb658'
audio, timer = replace_camera_payload((parent / 'audio.bin').read_bytes(),
    (parent / 'timer.bin').read_bytes(), (module / 'camera.bin').read_bytes(), old, new)

# Rebuild the original admitted halt helper before changing its exact Camera call.
halt_parent = O / 'm68-halt4'
halt = json.loads((halt_parent / 'report.json').read_text())
for path, expected in halt['source_sha256'].items():
    assert sha(R / path) == expected, path
for name, camera_boot in [('halt-baseline', old['symbols']['ahv_camera_app_bsd_boot']),
                          ('halt-rebound', new['symbols']['ahv_camera_app_bsd_boot'])]:
    h = OUT / name; h.mkdir()
    header = (halt_parent / 'bindings.h').read_text()
    needle = f'#define AHV_LEGACY_CAMERA_BOOT {old["symbols"]["ahv_camera_app_bsd_boot"]}u'
    assert header.count(needle) == 1
    (h / 'bindings.h').write_text(header.replace(needle, f'#define AHV_LEGACY_CAMERA_BOOT {camera_boot}u'))
    copy(halt_parent / 'halt.ld', h / 'halt.ld')
    for command in halt['commands']:
        run([arg.replace(str(halt_parent), str(h)) for arg in command])
    run(['llvm-nm', '-u', h / 'halt.elf'])
    run(['llvm-objcopy', '-O', 'binary', h / 'halt.elf', h / 'halt.bin'])
assert sha(OUT / 'halt-baseline/halt.bin') == halt['payload_sha256']
assert (parent / 'timer.bin').read_bytes()[0x7c00:0x7c00 + halt['payload_bytes']] == \
    (OUT / 'halt-baseline/halt.bin').read_bytes()
replacement = (OUT / 'halt-rebound/halt.bin').read_bytes()
assert len(replacement) == halt['payload_bytes'] == 900
timer = bytearray(timer)
timer[0x7c00:0x7c00 + len(replacement)] = replacement
(OUT / 'audio.bin').write_bytes(audio); (OUT / 'timer.bin').write_bytes(timer)

# Execute the same captured-loader preservation and error cases on the exact
# power source compiled into this legacy adapter (host C only, no MMIO).
run(['clang', '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', source / SHARED,
     R / 'tests/camera_gate0_test.c', source / SHARED / 'camera_gate0.c',
     '-o', OUT / 'power-policy-test'])
test = run([OUT / 'power-policy-test']).decode()
assert 'CAMERA_GATE0_SYNTHETIC_PASS' in test
modified = {str(p.relative_to(source)): sha(p) for p in source.rglob('*') if p.is_file() and
            (not (OLD_SOURCE / p.relative_to(source)).exists() or sha(p) != sha(OLD_SOURCE / p.relative_to(source)))}
result = dict(passed=True, profile='M68AP 4A102', manual_baseline_rebuild_identical=True,
    accepted_baseline_rebuild_identical=True, halt_baseline_rebuild_identical=True,
    module_entry=new['module_entry'], module_bytes=new['module_bytes'], module_sha256=new['module_sha256'],
    symbols=new['symbols'], analog_policy='verify 2.8 V, adopt if enabled; digital off; shared I/O verified 1.8 V',
    power_cleanup_error_separated=True, modified_private_original_sources=modified,
    rsb_per_transfer_irq_serialized=True, rsb_reference_source_sha256=sha(R / SHARED / 'camera_native.c'),
    original_source_tree_sha256={str(p.relative_to(source)): sha(p) for p in source.rglob('*') if p.is_file()},
    audio_sha256=sha(OUT / 'audio.bin'), timer_sha256=sha(OUT / 'timer.bin'),
    camera_bsd_entry=new['symbols']['ahv_camera_app_bsd_boot'],
    halt_rebound_sha256=sha(OUT / 'halt-rebound/halt.bin'), halt_bytes=len(replacement),
    synthetic_loader_preservation_test_passed=True, auto_camera_replay=False,
    boot_runtime_watchdog=False, kernel_unchanged=True, apple_userland_words_modified=0,
    physical_executed=False, device_access=False, parent_manifest_sha256=sha(parent / 'manifest.json'))
record(OUT / 'report.json', result)
print(json.dumps({k:v for k,v in result.items() if k not in ('symbols','original_source_tree_sha256')}, indent=2))
