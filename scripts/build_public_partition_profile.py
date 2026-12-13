"""Link the original root policy into a private exact-build work profile."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R))
from applehv.firmware import inspect_macho
from applehv.native_bindings import TABLE, select_bindings
from applehv.partition_policy import emit_partition_policy_header, validate_partition_policy
from scripts.patch_pinephone_xnu_psci_restart import thumb_branch
from scripts.verify_private_block_device_vtable import mapped_bytes

parser = argparse.ArgumentParser()
parser.add_argument('--build', choices=('4A102', '7E18'), required=True)
parser.add_argument('--base', type=Path, required=True)
parser.add_argument('--original', type=Path, required=True)
parser.add_argument('--out', type=Path, required=True)
args = parser.parse_args()
BASE, original, O = (p.resolve() for p in (args.base, args.original, args.out))
work_root = (R / 'work').resolve()
if not all(path.is_relative_to(work_root) for path in (BASE, original, O)):
    parser.error('base, original kernel and output must be beneath ignored work/')
if O.exists():
    parser.error('output directory already exists')


def sha(path):
    result = hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            result.update(chunk)
    return result.hexdigest()


profile = select_bindings(sha(original), args.build)
policy = validate_partition_policy(profile)
table_hash = sha(TABLE)
source_paths = [TABLE, R / 'applehv/partition_policy.py',
                R / 'platform/native/pinephone-xnu-storage/partition_policy.S',
                R / 'platform/native/pinephone-xnu-storage/partition_policy.c',
                R / 'platform/native/pinephone-xnu-storage/partition_policy.h']
source_hashes = {str(path.relative_to(R)): sha(path) for path in source_paths}
hook = int(policy['hook_address'], 16)
resume = int(policy['resume_address'], 16) | 1
stock = mapped_bytes(original.read_bytes(), inspect_macho(original)['commands'], hook, 4)
assert hashlib.sha256(stock).hexdigest() == policy['displaced_sha256']
legacy = args.build == '4A102'
if legacy:
    manifest = json.loads((BASE / 'manifest.json').read_text())
    base_files = {entry['name']: entry['sha256'] for entry in manifest['files']}
else:
    base_report = json.loads((BASE / 'build-report.json').read_text())
    base_files = base_report['files']
for name, digest in base_files.items():
    assert sha(BASE / name) == digest
kernel = bytearray((BASE / 'kernel.bin').read_bytes())
offset = hook - 0xc0000000
previous = kernel[offset:offset + 4]
if legacy:
    assert base_files['kernel.bin'] == '750538a652c5c27ddaff5358d4dc870a474165ecaeb153415b18ee1cdab1f4c4'
    assert hashlib.sha256(previous).hexdigest() == \
        'f8e0b92172a55af7061266aad30171e40a1021524ab6cc1dad5a0e62a7ff870c'
else:
    assert previous == stock
bootargs = bytearray((BASE / 'bootargs.bin').read_bytes())
data_top = struct.unpack_from('<I', bootargs, 0x10)[0]
assert data_top == (0x506e0000 if legacy else 0x50830000)
# The legacy profile already reserves a 64 KiB gap after storage and before display.
physical = 0x50690000 if legacy else data_top
if legacy:
    assert len((BASE / 'storage.bin').read_bytes()) <= 65536
    assert physical + 65536 == 0x506a0000
virtual = physical + 0x70000000
assert virtual % 65536 == 0
O.mkdir()
(O / 'policy-bindings.h').write_text(emit_partition_policy_header(profile))
(O / 'policy.ld').write_text(f'''SECTIONS {{ . = {virtual:#x};
 .text : {{ KEEP(*(.text.ahv_partition_policy)) *(.text*) *(.rodata*) }}
 .data : {{ *(.data*) }} .bss : {{ *(.bss*) *(COMMON) }}
 . = ALIGN(4); policy_end = .;
 /DISCARD/ : {{ *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }}
}} ASSERT(policy_end <= {virtual + 65536:#x}, "partition policy overflow")
''')
commands = []


def run(argv):
    argv = list(map(str, argv))
    commands.append(argv)
    return subprocess.check_output(argv, text=True, stderr=subprocess.STDOUT)


flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-mthumb',
         '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-O2',
         '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-fno-pic',
         '-Wall', '-Wextra', '-Werror', '-DAHV_PARTITION_POLICY_DIAGNOSTICS=1',
         '-include', str(O / 'policy-bindings.h'),
         '-I' + str(R / 'platform/native/pinephone-xnu-storage')]
objects = []
for name in ('partition_policy.S', 'partition_policy.c'):
    obj = O / (name + '.o')
    run(['clang', *flags, '-c', R / 'platform/native/pinephone-xnu-storage' / name,
         '-o', obj])
    objects.append(obj)
elf = O / 'policy.elf'
run(['ld.lld', '-T', O / 'policy.ld', '--entry=ahv_partition_policy_entry',
     f'--defsym=ahv_partition_policy_resume={resume:#x}', *objects, '-o', elf])
assert not run(['llvm-nm', '-u', elf]).strip()
symbols = {words[2]: int(words[0], 16) for line in run(['llvm-nm', '-an', elf]).splitlines()
           if len(words := line.split()) == 3}
assert symbols['ahv_partition_policy_entry'] == virtual
assert symbols['ahv_partition_policy_resume'] == resume
run(['llvm-objcopy', '-O', 'binary', elf, O / 'policy.raw'])
payload = (O / 'policy.raw').read_bytes()
assert len(payload) <= symbols['policy_end'] - virtual <= 65536
(O / 'policy.bin').write_bytes(payload.ljust(65536, b'\0'))
(O / 'policy-disassembly.txt').write_text(run(['llvm-objdump', '-d', elf]))
replacement = thumb_branch(hook, virtual)
kernel[offset:offset + 4] = replacement
new_data_top = data_top if legacy else physical + 65536
struct.pack_into('<I', bootargs, 0x10, new_data_top)
for name in base_files:
    shutil.copyfile(BASE / name, O / name)
(O / 'kernel.bin').write_bytes(kernel)
(O / 'bootargs.bin').write_bytes(bootargs)
all_files = {name: sha(O / name) for name in (*base_files, 'policy.bin')}
if legacy:
    for entry in manifest['files']:
        entry.update(sha256=all_files[entry['name']], bytes=(O / entry['name']).stat().st_size)
    manifest['files'].append({'name': 'policy.bin', 'bytes': 65536, 'sha256': all_files['policy.bin']})
    manifest['profile'] = 'shared-partition-readonly-4A102-regression'
    manifest['extra_loaders'] = [{'file': 'policy.bin', 'physical': hex(physical)}]
    (O / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    report = dict(build='4A102', physical_executed=False, qemu_only=True,
                  ppmr_diagnostic_only=True, guest_writes_volatile_only=True)
else:
    report = dict(base_report)
report.update(parent=str(BASE), root_child_readonly_policy_installed=True,
              files=all_files, binding_table_sha256=table_hash,
              original_kernel_sha256=sha(original), policy_source_sha256=source_hashes,
              policy_symbols={key: hex(value) for key, value in symbols.items()},
              policy_diagnostics=True, policy_load_physical=hex(physical),
              policy_hook=hex(hook), policy_resume=hex(resume),
              previous_hook_sha256=hashlib.sha256(previous).hexdigest(),
              replacement_hook_sha256=hashlib.sha256(replacement).hexdigest(),
              kernel_data_top_before=hex(data_top), kernel_data_top_after=hex(new_data_top),
              extra_loaders=[{'file': 'policy.bin', 'physical': hex(physical)}],
              policy_commands=commands)
assert sha(TABLE) == table_hash
assert all(sha(R / name) == digest for name, digest in source_hashes.items())
(O / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps({key: report[key] for key in ('build', 'files', 'policy_hook',
      'policy_resume', 'kernel_data_top_before', 'kernel_data_top_after',
      'root_child_readonly_policy_installed')}, indent=2))
