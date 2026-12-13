import unittest
from scripts.check_spinlock_ui_ab import read_records, summarize, compare


class SpinlockUiAbTest(unittest.TestCase):
    def test_long_gap_and_boundary_buckets(self):
        # Two seconds survives; a preceding bucket overlaps the phase start.
        raw = (b'AppleHV benchmark gap: count=2 begin=0000000000000000 end=0000000002dc6c00 sum=0000000002dc6c00 min=00000000016e3600 max=00000000016e3600\n'
               b'AppleHV benchmark late: count=60 begin=0000000002dc6c00 end=00000000044aa200 sum=000000000016e360 min=0000000000000000 max=0000000000075300\n'
               b'AppleHV heartbeat SWP: per_sec=36000 total=72000 top_pc=01020304 top_hits=36000 displaced=0\n')
        lengths = [len(x) for x in raw.splitlines(keepends=True)]
        offsets = [sum(lengths[:i+1]) for i in range(3)]
        records = read_records(raw, [{'end':o, 'monotonic':t} for o,t in zip(offsets,(12,13,14))])
        result = summarize(records, {'begin':10, 'end':15})
        self.assertEqual(result['gap']['sum_ms'], 2000)
        self.assertEqual(result['gap']['mean_ms'], 1000)
        self.assertEqual(result['late']['sum_ms'], 62.5)
        self.assertEqual(result['swp']['mean_per_second'], 36000)
        partial = summarize(records, {'begin':11, 'end':15})
        self.assertEqual(partial['gap']['samples'], 0)
        self.assertEqual(partial['gap']['excluded_boundary_buckets'], 1)

    def test_missing_samples_do_not_become_zero(self):
        a = {'phases':{'unlock':summarize([], {'begin':0,'end':30})}}
        result = compare(a,a)
        self.assertEqual(result['differences']['unlock']['gap'], {})
        self.assertNotIn('mean_ms',result['off']['phases']['unlock']['gap'])

    def test_reduction_and_zero_baseline(self):
        phase = {'gap':{'sum_ms':100,'mean_ms':10,'max_ms':20},
                 'late':{'sum_ms':0,'mean_ms':0,'max_ms':0},
                 'swp':{'mean_per_second':36000,'peak_per_second':36000}}
        on = dict(phase,swp={'mean_per_second':0,'peak_per_second':0})
        result = compare({'phases':{'unlock':phase}}, {'phases':{'unlock':on}})
        self.assertEqual(result['differences']['unlock']['swp']['mean_per_second']['percent'],-100)
        self.assertIsNone(result['differences']['unlock']['late']['mean_ms']['percent'])

    def test_incomplete_timeline_rejected(self):
        with self.assertRaises(ValueError):
            read_records(b'abc\n', [{'end':3,'monotonic':0}])

    def test_counter_mode_uses_actual_heartbeat_interval(self):
        raw = (b'AppleHV heartbeat SWP: per_sec=0 total=0 top_pc=01020304 top_hits=0 displaced=0 tick=00000000016e3600\n'
               b'AppleHV heartbeat SWP: per_sec=36000 total=72000 top_pc=01020304 top_hits=36000 displaced=0 tick=00000000044aa200\n')
        records = read_records(raw,[{'end':len(raw),'monotonic':100}],True)
        result = summarize(records,{'begin':0,'end':4})
        self.assertEqual(result['swp']['observed_seconds'],2)
        self.assertEqual(result['swp']['mean_per_second'],36000)
        self.assertEqual(result['swp']['traps'],72000)


if __name__ == '__main__':
    unittest.main()
