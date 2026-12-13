#!/usr/bin/env python3
"""Decode bounded early-MMU register checkpoints from an AHV1 host dump.

No device access. A partial log remains partial; recovery and an OS boot are
not inferred from a register snapshot or a diagnostic marker.
"""
import argparse
import json
from pathlib import Path
from decode_pinephone_sram_boot_log import decode, NEW_SRAM_ADDRESS


def interpret(data):
    journal = decode(data, journal_address=NEW_SRAM_ADDRESS)
    events = journal['events']
    clean = (not journal['missing_slots'] and not journal['partial_slots'] and
             journal['header']['wrap_count'] == 0 and
             journal['header']['next_seq'] < 508)

    def registers(stage, names):
        indices = [i for i, e in enumerate(events)
                   if e['kind'] == 1 and e['payload'] == stage]
        result = {'stage': stage, 'occurrences': len(indices), 'complete': False,
                  'registers': None, 'raw_halves': []}
        if len(indices) != 1:
            return result
        halves = []
        for event in events[indices[0] + 1:]:
            if event['kind'] != 3:
                break
            halves.append(event['payload'])
        result['raw_halves'] = halves
        if len(halves) != len(names) * 2 or any(x > 0xffff for x in halves):
            return result
        result['complete'] = clean
        if clean:
            result['registers'] = {name: halves[2*i] | halves[2*i+1] << 16
                                   for i, name in enumerate(names)}
        return result

    before = registers(113, ('sctlr', 'ttbr0', 'ttbr1', 'ttbcr', 'dacr'))
    after = registers(112, ('sctlr',))
    cleanup = registers(114, ('low_l1', 'low_l2'))
    stages = [event['payload'] for event in events if event['kind'] == 1]
    ordered = (all(stages.count(s) == 1 for s in (100, 110, 111, 113, 112)) and
               [s for s in stages if s in (100, 110, 111, 113, 112)] ==
               [100, 110, 111, 113, 112])
    mmu = bool(ordered and before['complete'] and after['complete'] and
               after['registers']['sctlr'] & 1)
    unmapped = bool(mmu and cleanup['complete'] and
                    stages.index(114) > stages.index(112) and
                    cleanup['registers'] == {'low_l1': 0, 'low_l2': 0})
    globals_ready = bool(unmapped and stages.count(115) == 1 and
                         stages.index(115) > stages.index(114))
    cpu_ready = bool(globals_ready and stages.count(116) == 1 and
                     stages.index(116) > stages.index(115))
    platform_ready = bool(cpu_ready and stages.count(117) == 1 and
                          stages.index(117) > stages.index(116))
    vm_returned = bool(platform_ready and stages.count(118) == 1 and
                       stages.index(118) > stages.index(117))
    return {'schema_version': 1, 'kind': 'pinephone-early-mmu-trace',
            'dump_sha256': journal['dump_sha256'], 'clean_journal': clean,
            'stages': stages, 'before_mmu': before, 'virtual_entry': after,
            'mmu_enable_confirmed': mmu, 'low_mapping_cleanup': cleanup,
            'low_journal_unmapped_confirmed': unmapped,
            'early_globals_checkpoint_confirmed': globals_ready,
            'cpu_bootstrap_checkpoint_confirmed': cpu_ready,
            'platform_init_checkpoint_confirmed': platform_ready,
            'vm_init_return_checkpoint_confirmed': vm_returned,
            'physical_execution_inferred': False, 'recovery_assessed': False,
            'os_boot_inferred': False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dump', type=Path, required=True)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    report = interpret(args.dump.read_bytes())
    output = json.dumps(report, indent=2) + '\n'
    if args.out:
        with args.out.open('x') as stream:
            stream.write(output)
    else:
        print(output, end='')


if __name__ == '__main__':
    main()
