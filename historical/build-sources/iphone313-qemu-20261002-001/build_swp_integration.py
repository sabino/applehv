"""Bind the frozen original SWP backend into fresh, reviewed CPU profiles.

Private local compatibility candidate only. The only kernel edit is the
reviewed user-undefined call. No test trap or synthetic PAR adapter is linked.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys

R = Path(__file__).resolve().parents[2]
H = Path(__file__).resolve().parent
E = H / 'parallel-swp'
sys.path.insert(0, str(R))
from applehv.firmware import inspect_macho
from applehv.native_bindings import TABLE, select_bindings
from applehv.swp_bindings import emit_swp_kernel_ops, verify_swp_sites
from scripts.run_swp_backend_probe import validate_exclusive_disassembly
from scripts.verify_private_block_device_vtable import mapped_bytes


def sha(path):
    result = hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            result.update(chunk)
    return result.hexdigest()


def byte_sha(data):
    return hashlib.sha256(data).hexdigest()


def arm_bl(site, target):
    delta = target - (site + 8)
    assert not delta % 4 and -(1 << 25) <= delta < (1 << 25)
    return struct.pack('<I', 0xeb000000 | ((delta >> 2) & 0xffffff))


def branch_target(site, data):
    word, = struct.unpack('<I', data)
    assert word >> 24 == 0xeb
    immediate = word & 0xffffff
    if immediate & 0x800000:
        immediate -= 1 << 24
    return site + 8 + (immediate << 2)


def checked_file(parent, name):
    assert isinstance(name, str) and Path(name).name == name
    path = parent / name
    assert path.is_file() and not path.is_symlink()
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', choices=('4A102', '7E18'), required=True)
    parser.add_argument('--cpu-profile', type=Path, required=True)
    parser.add_argument('--original', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    base, original, out = (path.resolve() for path in
                           (args.cpu_profile, args.original, args.out))
    assert H in base.parents and H in out.parents and not out.exists()
    assert R / 'work' in original.parents and not original.is_symlink()
    assert base != out and base not in out.parents
    freeze_path = E / 'swp-source-freeze.json'
    freeze = json.loads(freeze_path.read_text())
    assert freeze['source_frozen'] is True
    for name, digest in freeze['files'].items():
        assert sha(R / name) == digest, ('changed frozen public source', name)
    for name, digest in freeze['artifacts'].items():
        assert sha(R / name) == digest, ('changed frozen SWP receipt', name)
    profile = select_bindings(sha(original), args.build)
    stock_bytes = original.read_bytes()
    commands_macho = inspect_macho(original)['commands']
    verify_swp_sites(profile, lambda address, length:
                     mapped_bytes(stock_bytes, commands_macho, address, length))
    base_report_path = checked_file(base, 'build-report.json')
    base_report = json.loads(base_report_path.read_text())
    assert base_report['build'] == args.build
    assert base_report['cpu_lifecycle_integrated'] is True
    cpu_sources = base_report['cpu_source_sha256']
    assert isinstance(cpu_sources, dict) and cpu_sources
    for name, digest in cpu_sources.items():
        assert sha(R / name) == digest, ('CPU input source changed', name)
    base_files = base_report['files']
    assert isinstance(base_files, dict) and base_files
    for name, digest in base_files.items():
        assert sha(checked_file(base, name)) == digest, ('base file changed', name)
    manifest_path = base / 'manifest.json'
    manifest = None
    manifest_size_repairs = []
    if manifest_path.exists():
        manifest = json.loads(manifest_path.read_text())
        for entry in manifest['files']:
            assert base_files[entry['name']] == entry['sha256']
            actual_bytes = (base / entry['name']).stat().st_size
            if actual_bytes != entry['bytes']:
                # The reviewed CPU wrapper attachment updated its content
                # hash but retained the old initializer's byte count. Repair
                # only this exact metadata defect in the fresh output; the
                # baseline and its fully hashed binary remain untouched.
                wrapper = base_report['cpu_el2_wrapper']
                assert args.build == '4A102'
                assert entry['name'] == wrapper['file'] == 'qemu-initializer.bin'
                assert entry['sha256'] == wrapper['sha256'] == (
                    '47a79002fca806bf04c3de06030287f10fdeb530116a32a6ece34c3f19df3b20')
                assert (entry['bytes'], actual_bytes) == (6548, 10644)
                manifest_size_repairs.append({'file': entry['name'],
                                             'before': entry['bytes'], 'after': actual_bytes})
    cpu_elf = checked_file(base, 'cpu.elf')
    assert sha(cpu_elf) == base_report['cpu_elf_sha256']
    cpu_symbols_path = checked_file(base, 'cpu-symbols.json')
    cpu_symbols_receipt = json.loads(cpu_symbols_path.read_text())
    assert isinstance(cpu_symbols_receipt, dict) and cpu_symbols_receipt
    assert len((base / 'policy.bin').read_bytes()) == 65536
    loaders = [loader for loader in base_report['extra_loaders']
               if loader['file'] == 'policy.bin']
    assert len(loaders) == 1
    physical = int(loaders[0]['physical'], 0)
    legacy = args.build == '4A102'
    assert physical == (0x50690000 if legacy else 0x50830000)
    virtual = physical + 0x70000000
    assert int(base_report['cpu_state_va'], 0) == virtual + 0xe040
    assert int(base_report['cpu_layout']['CPU_STATE_VA'], 0) == virtual + 0xe040
    before_policy = (base / 'policy.bin').read_bytes()
    assert before_policy[0x1000:0x4000] == bytes(0x3000), 'SWP reservation already used'
    # The boot loader publishes the exact linear guest RAM span. Exclude the
    # entire kernel/helper reservation below data_top and all emulated MMIO,
    # framebuffer and volatile block-COW backing outside this span.
    bootargs = (base / 'bootargs.bin').read_bytes()
    va_base, pa_base, memory_bytes, data_top = struct.unpack_from('<4I', bootargs, 4)
    assert (va_base, pa_base, memory_bytes) == (0xc0000000, 0x50000000, 0x07400000)
    assert data_top == (0x506e0000 if legacy else 0x50840000)
    ram_end = pa_base + memory_bytes
    assert physical + 65536 <= data_top < ram_end <= 0x57400000
    kernel = bytearray((base / 'kernel.bin').read_bytes())
    before_kernel = bytes(kernel)
    swp = profile['swp_binding']
    site_guards = {}
    for name, record in swp['sites'].items():
        offset = int(record['address'], 16) - va_base
        data = bytes(kernel[offset:offset + record['length']])
        assert len(data) == record['length']
        site_guards[name] = byte_sha(data)
        if name != 'user_undef_call' or not legacy:
            assert site_guards[name] == record['expected_bytes_sha256'], name
    site = int(swp['sites']['user_undef_call']['address'], 16)
    site_offset = site - va_base
    previous = bytes(kernel[site_offset:site_offset + 4])
    transition = None
    if legacy:
        transition_path = E / 'legacy-swp-transition-guard.json'
        transition = json.loads(transition_path.read_text())
        assert site == int(transition['old_user_undef_site'], 16)
        assert byte_sha(previous) == transition['old_site_sha256']
        assert branch_target(site, previous) == int(transition['old_branch_target'], 16)
        timer = checked_file(base, 'timer.bin')
        assert sha(timer) == transition['file_sha256']
        prefix = timer.read_bytes()[transition['offset']:
                                    transition['offset'] + transition['prefix_bytes']]
        assert byte_sha(prefix) == transition['prefix_sha256']
    else:
        assert branch_target(site, previous) == int(swp['symbols']['stock_undef']['address'], 16)
    evidence_paths = [freeze_path, E / 'swp-integration-recipe.json',
                      E / 'production-pte-evidence-7e18.json',
                      E / 'legacy-swp-transition-guard.json', Path(__file__).resolve(),
                      base_report_path, cpu_elf, cpu_symbols_path, original]
    if manifest is not None:
        evidence_paths.append(manifest_path)
    inputs = {str(path.relative_to(R)): sha(path) for path in evidence_paths}
    inputs.update({str((base / name).relative_to(R)): digest
                   for name, digest in base_files.items()})
    sources = {**freeze['files'], **freeze['artifacts'], **cpu_sources, **inputs}
    recipe = json.loads((E / 'swp-integration-recipe.json').read_text())
    compile_flags = list(recipe['compiler_flags']) + ['-fno-pic', '-mfpu=none']
    out.mkdir()
    commands = []

    def run(argv):
        argv = list(map(str, argv))
        assert not any(token in ' '.join(argv) for token in
                       recipe['forbidden_production_probe_options'])
        commands.append(argv)
        return subprocess.check_output(argv, text=True, stderr=subprocess.STDOUT, cwd=out)

    cpu_symbols = {words[2]: int(words[0], 16)
                   for line in run(['llvm-nm', '-an', cpu_elf]).splitlines()
                   if len(words := line.split()) == 3}
    assert cpu_symbols == {name: int(value, 0) for name, value in cpu_symbols_receipt.items()}
    assert cpu_symbols['ahv_cpu_lifecycle_state'] == virtual + 0xe040
    external_names = ('ahv_a53_runtime_eligible', 'ahv_a53_read_runtime_sample')
    for name in external_names:
        assert virtual + 0x4000 <= (cpu_symbols[name] & ~1) < virtual + 0xc000, name
    kernel_ops = out / 'swp-kernel-ops.c'
    kernel_ops.write_text(emit_swp_kernel_ops(profile, 'ahv_swp_kernel'))
    # Arm DDI0406C.d B4.1.112: Inner WB is 5/7 and Outer WB is 1/3.
    # For a Non-secure, non-shareable translation, PAR.NS and PAR.NOS may
    # be UNKNOWN. Enumerate just those two bits; do not ignore arbitrary
    # unknown bits or approve missing Normal/WB fields (including QEMU's
    # PA+NS-only successful PAR). A53 PAR[8] is RES0. SH=0 is required by
    # this initial whitelist. Actual hardware PAR has not been measured.
    attributes = sorted(cache | ns | nos for cache in (0x54, 0x5c, 0x74, 0x7c)
                        for ns in (0, 0x200) for nos in (0, 0x400))
    binding_c = out / 'swp-platform-binding.c'
    lines = ['/* Original private configuration data; no guest instructions. */',
             '#include "swp_bridge.h"', '#include "swp_platform_a53.h"',
             'extern const struct ahv_swp_kernel_ops ahv_swp_kernel;',
             'static const struct ahv_swp_ram_region ram[] = {']
    lines += [f'    {{0x{data_top:08x}u, 0x{ram_end - data_top:08x}u, 0x{value:03x}u}},'
              for value in attributes]
    lines += ['};', 'static const struct ahv_swp_a53_context context = {',
              f'    (const AhvA53Lifecycle *)(uintptr_t)0x{virtual + 0xe040:08x}u,',
              '    ram, sizeof(ram) / sizeof(ram[0])', '};',
              'static const struct ahv_swp_platform_ops platform = {',
              '    ahv_swp_a53_enter, ahv_swp_a53_leave, ahv_swp_a53_allow_translation,',
              '    (void *)&context', '};',
              'const struct ahv_swp_binding ahv_swp_binding = {',
              '    &ahv_swp_kernel, &platform', '};', '']
    binding_c.write_text('\n'.join(lines))
    linker = out / 'swp.ld'
    linker.write_text(f'''SECTIONS {{ . = {virtual + 0x1000:#x};
 .text : {{ *(.text*) }} .rodata : {{ *(.rodata*) }}
 .data : {{ *(.data*) }} .bss : {{ *(.bss*) *(COMMON) }}
 . = ALIGN(4); ahv_swp_end = .;
 /DISCARD/ : {{ *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }}
}} ASSERT(ahv_swp_end <= {virtual + 0x4000:#x}, "SWP reservation overflow")
''')
    compat = R / recipe['source_directory']
    objects = []
    for source in [compat / name for name in recipe['production_sources']] + [kernel_ops, binding_c]:
        obj = out / (source.name + '.o')
        run(['clang', *compile_flags, '-I', compat, '-c', source, '-o', obj])
        objects.append(obj)
    elf = out / 'swp.elf'
    run(['ld.lld', '-T', linker, '--entry=ahv_swp_bridge_entry',
         '--just-symbols=' + str(cpu_elf), *objects, '-o', elf])
    assert not run(['llvm-nm', '-u', elf]).strip(), 'unexpected external symbol'
    symbols = {words[2]: int(words[0], 16)
               for line in run(['llvm-nm', '-an', elf]).splitlines()
               if len(words := line.split()) == 3}
    for name in external_names:
        assert symbols[name] == cpu_symbols[name]
    bridge_entry = symbols['ahv_swp_bridge_entry']
    assert virtual + 0x1000 <= bridge_entry < symbols['ahv_swp_end'] <= virtual + 0x4000
    assert bridge_entry % 4 == 0
    disassembly = run(['llvm-objdump', '-d', elf])
    assert validate_exclusive_disassembly(disassembly, False)
    instruction_text = '\n'.join(re.sub(r'^\s*[0-9a-f]+:\s+[0-9a-f]{8}\s+', '', line)
                                 for line in disassembly.splitlines() if re.match(r'^\s*[0-9a-f]+:', line))
    assert not re.search(r'\b(?:v(?:add|mov|ldr|str|push|pop|mrs|msr|ldm|stm)|__wrap_)\b', instruction_text)
    assert '__wrap_ahv_swp_translate_user' not in symbols
    (out / 'swp-disassembly.txt').write_text(disassembly)
    run(['llvm-objcopy', '-O', 'binary', elf, out / 'swp.raw'])
    payload = (out / 'swp.raw').read_bytes()
    assert 0 < len(payload) <= symbols['ahv_swp_end'] - (virtual + 0x1000) <= 0x3000
    policy = bytearray(before_policy)
    policy[0x1000:0x1000 + len(payload)] = payload
    assert bytes(policy[:0x1000]) == before_policy[:0x1000]
    assert bytes(policy[0x4000:]) == before_policy[0x4000:]
    replacement = arm_bl(site, bridge_entry)
    assert branch_target(site, replacement) == bridge_entry
    kernel[site_offset:site_offset + 4] = replacement
    assert kernel[:site_offset] == before_kernel[:site_offset]
    assert kernel[site_offset + 4:] == before_kernel[site_offset + 4:]
    for name in base_files:
        shutil.copyfile(base / name, out / name)
    for name in ('cpu.elf', 'cpu-symbols.json'):
        if name not in base_files:
            shutil.copyfile(base / name, out / name)
    (out / 'kernel.bin').write_bytes(kernel)
    (out / 'policy.bin').write_bytes(policy)
    all_files = {name: sha(out / name) for name in base_files}
    if manifest is not None:
        for entry in manifest['files']:
            entry.update(sha256=all_files[entry['name']], bytes=(out / entry['name']).stat().st_size)
        manifest['profile'] = 'shared-cpu-swp-bounded-atomic-' + args.build
        (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    for name, digest in sources.items():
        assert sha(R / name) == digest, ('input changed during build', name)
    par_policy = {
        'physical_start': hex(data_top), 'physical_end_exclusive': hex(ram_end),
        'source': 'Exact guest bootargs physical RAM span, narrowed above data_top',
        'exact_par_low12_patterns': [hex(value) for value in attributes],
        'normal_inner_and_outer_writeback_required': True,
        'shareable_accepted': False,
        'ns_nos_handling': 'Enumerated architecturally UNKNOWN NS/NOS bits only',
        'primary_sources': [
            {'document': 'Arm DDI0406C.d, B4.1.112, pp. B4-1658..1660',
             'url': 'https://documentation-service.arm.com/static/5f8daeb7f86e16515cdb8c4e'},
            {'document': 'Cortex-A53 TRM, 4.5.60 PAR',
             'url': 'https://documentation-service.arm.com/static/5e9075f9c8052b1608761519'}],
        'same_stop_pte_evidence': str((E / 'production-pte-evidence-7e18.json').relative_to(R)),
        'evidence_scope': '7E18 one active address space; no whole-system or 4A102 PTE claim',
        'hardware_par_attributes_measured': False,
        'qemu_missing_attributes_accepted': False,
    }
    report = dict(base_report)
    report.update(parent=str(base), files=all_files, swp_bounded_atomic_installed=True,
                  swp_original_kernel_sha256=sha(original), swp_source_sha256=sources,
                  swp_binding_table_sha256=sha(TABLE), swp_commands=commands,
                  swp_symbols={name: hex(value) for name, value in symbols.items()},
                  swp_cpu_external_symbols={name: hex(cpu_symbols[name]) for name in external_names},
                  swp_cpu_elf_sha256=sha(cpu_elf), swp_cpu_state_virtual=hex(virtual + 0xe040),
                  swp_entry_virtual=hex(bridge_entry), swp_hook_virtual=hex(site),
                  swp_previous_hook_sha256=byte_sha(previous),
                  swp_replacement_hook_sha256=byte_sha(replacement),
                  swp_kernel_changed_offsets=[site_offset + index for index in range(4)
                                              if previous[index] != replacement[index]],
                  swp_stage_site_guards_before=site_guards, swp_legacy_transition=transition,
                  swp_manifest_size_repairs=manifest_size_repairs,
                  swp_original_all_sites_verified=True, swp_adjacent_exclusives_verified=True,
                  swp_code_and_data_bytes=len(payload), swp_ram_par_policy=par_policy,
                  swp_firmware_synthetic_trap_or_par_adapter=False,
                  swp_lifecycle_code_duplicated=False, swp_non_swp_regions_unchanged=True,
                  physical_executed=False, qemu_only=True,
                  swp_real_trap_and_par_not_verified=True)
    report['swp_artifacts'] = {name: sha(out / name) for name in
                               ('swp.elf', 'swp.raw', 'swp-disassembly.txt',
                                'swp-platform-binding.c', 'swp-kernel-ops.c', 'swp.ld')}
    (out / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: report[key] for key in
                     ('build', 'swp_bounded_atomic_installed', 'swp_entry_virtual',
                      'swp_hook_virtual', 'swp_code_and_data_bytes', 'swp_artifacts')}, indent=2))


if __name__ == '__main__':
    main()
