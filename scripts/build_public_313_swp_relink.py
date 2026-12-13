"""Relink the 7E18 SWP bridge against a checked local CPU helper."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import sys

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R))
from scripts.build_pinephone_xnu_power_diagnostic import arm_branch, branch_target


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('base', 'previous', 'cpu', 'boot-raw', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    base, previous, cpu, boot_raw, O = (getattr(args, name).resolve() for name in
                                        ('base', 'previous', 'cpu', 'boot_raw', 'out'))
    work_root = (R / 'work').resolve()
    if not all(path.is_relative_to(work_root) for path in
               (base, previous, cpu, boot_raw, O)):
        parser.error('all inputs and output must be beneath ignored work/')
    if O.exists():
        parser.error('output directory already exists')
    old_cpu = previous / 'cpu.elf'
    old_report = json.loads((previous / 'build-report.json').read_text())
    commands = []

    def run(argv):
        argv = list(map(str, argv))
        commands.append(argv)
        return subprocess.check_output(argv, text=True, stderr=subprocess.STDOUT, cwd=R)

    def symbols(p):
        return {w[2]: int(w[0], 16) for line in run(['llvm-nm', '-an', p]).splitlines()
                if len(w := line.split()) == 3}

    link = next(c for c in old_report['swp_commands'] if c[0] == 'ld.lld')
    objects = [Path(s).resolve() for s in link if s.endswith('.o')]
    if not objects or not all(p.is_relative_to(work_root) and p.is_file()
                              for p in objects):
        parser.error('previous SWP link objects must exist beneath ignored work/')
    inputs = [Path(__file__).resolve(), cpu, old_cpu, previous / 'swp.ld',
              previous / 'swp.raw', previous / 'swp.elf', previous / 'build-report.json',
              boot_raw, *objects, *base.iterdir()]
    inputs = [p for p in inputs if p.is_file()]
    initial = {str(p.relative_to(R)): sha(p) for p in inputs}
    assert sha(cpu) == '834e2c93d1c4230ad673588476c421ff90910c3420326847d867caf5ac3e50a0'
    assert sha(old_cpu) == old_report['swp_cpu_elf_sha256']
    assert sha(base / 'policy.bin') == '651f086913765829bd3dabce031f90dcd0f2a4dbddbb1a4d14f1702729003c7e'
    assert sha(base / 'module.bin') == 'f74c4ccf258e7c972adad430983f4a2f4c7517f8fe2645a000fa0255868f23c1'
    assert sha(previous / 'swp.raw') == old_report['swp_artifacts']['swp.raw']
    for name, digest in old_report['swp_source_sha256'].items():
        if name.startswith('platform/native/pinephone-xnu-compat/'):
            assert sha(R / name) == digest
            initial[name] = digest
    O.mkdir()
    before = (base / 'policy.bin').read_bytes()
    assert len(before) == 65536
    run(['llvm-objcopy', '-O', 'binary', cpu, O / 'loaded-cpu.raw'])
    cpu_raw = (O / 'loaded-cpu.raw').read_bytes()
    assert before[0x4000:0x4000 + len(cpu_raw)] == cpu_raw
    old_raw = (previous / 'swp.raw').read_bytes()
    assert before[0x1000:0x1000 + len(old_raw)] == old_raw
    old_symbols, new_symbols = symbols(old_cpu), symbols(cpu)
    # Same objects and link order reproduce the baseline; only the symbol
    # provider changes in the repaired link. No source or decoding change.
    for label, provider in [('baseline', old_cpu), ('relinked', cpu)]:
        output = O / (label + '.elf')
        run(['ld.lld', '-T', previous / 'swp.ld', '--entry=ahv_swp_bridge_entry',
             '--just-symbols=' + str(provider), *objects, '-o', output])
        assert not run(['llvm-nm', '-u', output]).strip()
        run(['llvm-objcopy', '-O', 'binary', output, O / (label + '.raw')])
    assert (O / 'baseline.raw').read_bytes() == old_raw
    repaired = (O / 'relinked.raw').read_bytes()
    assert len(repaired) == len(old_raw)
    bindings = [('ahv_a53_read_runtime_sample', 0xc0831384),
                ('ahv_a53_runtime_eligible', 0xc0831390)]
    fixes = []
    expected = bytearray(old_raw)
    for name, site in bindings:
        off = site - 0xc0831000
        old, new = old_symbols[name], new_symbols[name]
        assert old != new
        assert old_raw[off:off+4] == arm_branch(site, old, True)
        assert repaired[off:off+4] == arm_branch(site, new, True)
        expected[off:off+4] = arm_branch(site, new, True)
        fixes.append({'symbol': name, 'site': hex(site), 'old_target': hex(old),
                      'new_target': hex(new), 'before': old_raw[off:off+4].hex(),
                      'after': repaired[off:off+4].hex()})
    assert repaired == expected, 'Unplanned difference from complete compiler relink'
    final_symbols = symbols(O / 'relinked.elf')
    for name, site in bindings:
        assert final_symbols[name] == new_symbols[name]
        off = site - 0xc0831000
        assert branch_target(site, repaired[off:off+4]) == new_symbols[name]
    after = bytearray(before)
    after[0x1000:0x1000+len(repaired)] = repaired
    changed = [i for i, (a, b) in enumerate(zip(before, after)) if a != b]
    assert changed == [0x1384, 0x1390]
    assert before[0x4000:] == after[0x4000:]
    (O / 'swp-disassembly.txt').write_text(run(['llvm-objdump', '-d', O / 'relinked.elf']))
    (O / 'cpu-disassembly.txt').write_text(run(['llvm-objdump', '-d', cpu]))
    assert all(sha(R / p) == digest for p, digest in initial.items())
    with (O / 'policy.bin').open('xb') as stream:
        stream.write(after)
    report = {'passed': True, 'physical_executed': False, 'qemu_executed': False,
              'stage3_passed': False, 'public_changes': [],
              'input_sha256': initial, 'policy_sha256': sha(O / 'policy.bin'),
              'policy_bytes': len(after), 'changed_offsets': [hex(i) for i in changed],
              'fixes': fixes, 'full_baseline_relink_identical': True,
              'full_repaired_relink_only_two_external_call_words_changed': True,
              'actual_cpu_payload_matches_symbol_elf': True,
              'other_policy_ranges_unchanged': True, 'all_other_inputs_unchanged': True,
              'watchdog_module_unchanged': True, 'kernel_unchanged': True,
              'initializer_unchanged': True, 'undefined_symbols': [],
              'cause': 'CPU relink shifted imported helpers; SWP retained old direct BL destinations.',
              'panic_match': {'fault_pc': '0xea967e90', 'post_pop_sp': '0xea967eb0',
                 'sample_stack_bytes_below_entry_sp': 32, 'saved_r6_offset': 24,
                 'saved_lr_offset': 28, 'observed_r6': 2,
                 'stale_sample_target': '0xc0834bb8',
                 'instructions': ['mrc p15,0,r1,c2,c0,2', 'str r1,[r0,#24]',
                                  'str sp,[r0,#28]', 'bx lr'],
                 'effect': 'TTBCR2 overwrites saved r6; sampleSP overwrites saved LR; POP jumps to stack.',
                 'observed_lr': '0xc08313ac',
                 'observed_lr_role': 'return from restore_if immediately before failed-enter POP'},
              'qemu_limit': 'QEMU A53 executes SWP directly; a normal boot is regression coverage, not evidence of real SWP trap recovery.',
              'commands': commands,
              'artifacts': {p.name: sha(p) for p in O.iterdir() if p.is_file()}}
    with (O / 'build-report.json').open('x') as stream:
        json.dump(report, stream, indent=2)
        stream.write('\n')
    print(json.dumps({'policy_sha256': report['policy_sha256'],
                      'report_sha256': sha(O / 'build-report.json'), 'fixes': fixes}, indent=2))


if __name__ == '__main__':
    main()
