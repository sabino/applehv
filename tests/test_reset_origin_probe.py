"""Original reset-qualifier fixture integrity and evidence rejection controls."""
from copy import deepcopy
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from scripts.run_reset_origin_probe import (ESR, FIXTURE, MAGIC, PRODUCTION,
                                            cases, validate_witness)


class ResetOriginProbeTest(unittest.TestCase):
    def fixture(self, accepted):
        symbols = dict(_start=0x1000, fixture_el2=0x1100, ahv_el2_a32_reset=0x1200,
                       ahv_el2_reset_unexpected=0x1264, fixture_sink_park=0x1500,
                       fixture_failure_park=0x1600, fixture_el3_vectors=0x2000)
        case = dict(esr=ESR, spsr=0x1f3 if accepted else 0x1d0,
                    request=MAGIC, accepted=accepted)
        trace = [0x1000, 0x1100, 0x1200]
        state = [12, case['esr'], case['spsr'], MAGIC, *([0] * 9), 8]
        if accepted:
            trace += [0x1240, 0x2400, 0x1500]
            state[4:9] = [1, 0x84000009, 0x5e000000, 0x1244, 0x3c9]
            state[12] = 12
        else:
            trace += [0x1264]
        witness = dict(pc_trace=trace, state_words=state, stop_pc=trace[-1],
                       final_cpsr=0x3cd if accepted else 0x3c9,
                       handler_sha256_before='a' * 64, handler_sha256_after='a' * 64)
        return case, witness, symbols

    def valid(self, case, witness, symbols):
        return validate_witness(case, witness, symbols, 0x1240,
                                [0x1250, 0x1254, 0x125c], 'a' * 64)

    def test_acceptance_requires_input_code_and_actual_el3_sink_evidence(self):
        case, witness, symbols = self.fixture(True)
        self.assertTrue(self.valid(case, witness, symbols))
        for index in (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13):
            bad = deepcopy(witness)
            bad['state_words'][index] ^= 1
            with self.subTest(state_word=index):
                self.assertFalse(self.valid(case, bad, symbols))
        for missing_pc in (0x1100, 0x1200, 0x1240, 0x2400):
            bad = deepcopy(witness)
            bad['pc_trace'].remove(missing_pc)
            self.assertFalse(self.valid(case, bad, symbols))
        for key in ('handler_sha256_before', 'handler_sha256_after'):
            bad = deepcopy(witness)
            bad[key] = 'b' * 64
            self.assertFalse(self.valid(case, bad, symbols))
        bad = deepcopy(witness)
        bad['pc_trace'] = [0x1000, 0x1100, 0x1240, 0x1200, 0x2400, 0x1500]
        self.assertFalse(self.valid(case, bad, symbols))

    def test_rejection_requires_park_without_smc_watchdog_or_exception(self):
        case, witness, symbols = self.fixture(False)
        self.assertTrue(self.valid(case, witness, symbols))
        for forbidden in (0x1240, 0x1250, 0x1254, 0x125c, 0x1500, 0x1600, 0x2400):
            bad = deepcopy(witness)
            bad['pc_trace'].insert(-1, forbidden)
            self.assertFalse(self.valid(case, bad, symbols))
        for index in range(4, 14):
            bad = deepcopy(witness)
            bad['state_words'][index] ^= 1
            self.assertFalse(self.valid(case, bad, symbols))
        for key in tuple(witness):
            bad = deepcopy(witness)
            del bad[key]
            self.assertFalse(self.valid(case, bad, symbols))
        bad = deepcopy(witness)
        bad['pc_trace'] *= 128
        self.assertFalse(self.valid(case, bad, symbols))
        bad = deepcopy(witness)
        bad['error'] = 'bounded debugger timeout'
        self.assertFalse(self.valid(case, bad, symbols))

    def test_compiled_handler_is_unchanged_and_slot_bound_is_enforced(self):
        if not all(shutil.which(tool) for tool in ('clang', 'ld.lld', 'llvm-objcopy')):
            self.skipTest('AArch64 LLVM tools unavailable')
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary)

            def command(args):
                return subprocess.run(list(map(str, args)), cwd=out, check=True,
                                      capture_output=True, timeout=10)

            for source, name in ((FIXTURE / 'probe.S', 'probe'), (PRODUCTION, 'reset')):
                command(['clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                         '-c', source, '-o', out / (name + '.o')])
            link = ['ld.lld', '-T', FIXTURE / 'link.ld', '-o', out / 'probe.elf',
                    out / 'probe.o', out / 'reset.o']
            command(link)
            for section, source, target in (('.reset', 'probe.elf', 'linked.bin'),
                                            ('.text', 'reset.o', 'original.bin')):
                command(['llvm-objcopy', '--only-section=' + section, '-O', 'binary',
                         out / source, out / target])
            original = (out / 'original.bin').read_bytes()
            self.assertGreater(len(original), 0)
            self.assertLessEqual(len(original), 112)
            self.assertEqual((out / 'linked.bin').read_bytes(), original)
            (out / 'overflow.S').write_text('.section .text, "ax"\n.space 116\n')
            command(['clang', '--target=aarch64-none-elf', '-mcpu=cortex-a53',
                     '-c', out / 'overflow.S', '-o', out / 'overflow.o'])
            with self.assertRaises(subprocess.CalledProcessError) as failure:
                command([*link, out / 'overflow.o'])
            self.assertIn(b'Production EL2 reset handler', failure.exception.stderr)

    def test_cases_include_arm_thumb_reserved_iss_and_distinct_origins(self):
        inputs = {case['name']: case for case in cases()}
        self.assertEqual(len(inputs), len(cases()))
        self.assertEqual(inputs['svc-arm']['spsr'] & 0x3f, 0x13)
        self.assertEqual(inputs['svc-thumb']['spsr'] & 0x3f, 0x33)
        for bit in range(16, 25):
            case = inputs[f'svc-reserved-iss-bit-{bit}']
            self.assertTrue(case['accepted'])
            self.assertEqual(case['esr'], ESR | (1 << bit))
        for name in ('usr32', 'sys32', 'irq32', 'fiq32', 'abt32', 'und32', 'a64-el1h',
                     'a64-el0t', 'hvc64-ec', 'wrong-il', 'wrong-immediate', 'zero-request'):
            self.assertFalse(inputs[name]['accepted'])


if __name__ == '__main__':
    unittest.main()
