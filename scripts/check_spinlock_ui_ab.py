#!/usr/bin/env python3
"""Compare marked UI windows in two timestamped, read-only UART captures.

Display sample buckets that cross a phase boundary are excluded. Replay markers
and probes use the same generic counter. Manual windows use host UART arrivals;
the output preserves that distinction and the limits of either comparison.
"""
import argparse
import bisect
import hashlib
import json
from pathlib import Path
import re

FREQUENCY = 24000000
PERF = re.compile(r"AppleHV benchmark (gap|late): count=(\d+) begin=([0-9a-f]{16}) end=([0-9a-f]{16}) sum=([0-9a-f]{16}) min=([0-9a-f]{16}) max=([0-9a-f]{16})")
SWP_BASE = r"heartbeat SWP: per_sec=(\d+) total=(\d+) top_pc=[0-9a-f]{8} top_hits=\d+ displaced=\d+"
SWP = re.compile(SWP_BASE)
SWP_COUNTER = re.compile(SWP_BASE + r" tick=([0-9a-f]{16})")
PHASE = re.compile(r"benchmark phase: name=(\w+) boundary=([12]) tick=([0-9a-f]{16})")


def read_records(raw, timeline, counter_mode=False):
    offsets = [x['end'] for x in timeline]
    if not offsets or offsets != sorted(set(offsets)) or offsets[-1] != len(raw):
        raise ValueError('timeline must cover the capture with increasing offsets')
    times = [x['monotonic'] for x in timeline]
    if times != sorted(times):
        raise ValueError('timeline timestamps must increase')
    records, offset, previous_swp_tick, previous_swp_total = [], 0, None, None
    for line in raw.splitlines(keepends=True):
        offset += len(line)
        arrival = times[bisect.bisect_left(offsets, offset)]
        text = line.decode('latin1')
        match = PERF.search(text)
        if match:
            kind, count, *values = match.groups()
            begin, end, total, minimum, maximum = [int(x, 16) for x in values]
            if end < begin or not int(count) or not minimum <= maximum:
                raise ValueError('invalid display sample bucket')
            records.append(dict(kind=kind, count=int(count), sum=total,
                                min=minimum, max=maximum,
                                end=end/FREQUENCY if counter_mode else arrival,
                                begin=begin/FREQUENCY if counter_mode else
                                      arrival - (end - begin) / FREQUENCY))
        match = (SWP_COUNTER if counter_mode else SWP).search(text)
        if match:
            if counter_mode:
                tick, total = int(match[3], 16), int(match[2])
                if previous_swp_tick is None:
                    previous_swp_tick, previous_swp_total = tick, total
                    continue
                if tick <= previous_swp_tick:
                    raise ValueError('SWP counter timestamps must increase')
                start, finish = previous_swp_tick/FREQUENCY, tick/FREQUENCY
                traps = (total-previous_swp_total) & 0xffffffff
                previous_swp_tick, previous_swp_total = tick, total
            else:
                start, finish, traps = arrival-1, arrival, int(match[1])
            records.append(dict(kind='swp', count=1, rate=traps/(finish-start),
                                traps=traps, total=int(match[2]),
                                begin=start, end=finish))
    return records


def summarize(records, phase):
    begin, end = phase['begin'], phase['end']
    if end <= begin:
        raise ValueError('phase must have positive duration')
    result = {'duration_seconds': end-begin}
    for kind in ('gap', 'late', 'swp'):
        rows = [r for r in records if r['kind'] == kind and
                r['begin'] >= begin and r['end'] <= end]
        crossing = [r for r in records if r['kind'] == kind and
                    r['end'] > begin and r['begin'] < end and r not in rows]
        metric = {'samples': sum(r['count'] for r in rows),
                  'buckets': len(rows), 'excluded_boundary_buckets': len(crossing)}
        if rows and kind == 'swp':
            seconds = sum(r['end']-r['begin'] for r in rows)
            metric.update(mean_per_second=sum(r['traps'] for r in rows)/seconds,
                          observed_seconds=seconds,
                          traps=sum(r['traps'] for r in rows),
                          max_interval_seconds=max(r['end']-r['begin'] for r in rows),
                          peak_per_second=max(r['rate'] for r in rows))
        elif rows:
            total = sum(r['sum'] for r in rows)
            metric.update(sum_ms=total/FREQUENCY*1000,
                          mean_ms=total/metric['samples']/FREQUENCY*1000,
                          max_ms=max(r['max'] for r in rows)/FREQUENCY*1000)
        result[kind] = metric
    return result


def load_run(directory):
    directory = Path(directory)
    raw = (directory/'uart-live.raw').read_bytes()
    timeline = [json.loads(line) for line in
                (directory/'timeline.jsonl').read_text().splitlines()]
    marker_matches = list(PHASE.finditer(raw.decode('latin1')))
    counter_mode = bool(marker_matches)
    if counter_mode:
        active, phases = {}, []
        for match in marker_matches:
            name, boundary, tick = match.groups()
            if boundary == '1':
                if name in active:
                    raise ValueError('duplicate phase start')
                active[name] = int(tick,16)/FREQUENCY
            else:
                if name not in active:
                    raise ValueError('phase end without start')
                phases.append(dict(name=name, begin=active.pop(name),
                                   end=int(tick,16)/FREQUENCY))
        if active:
            raise ValueError('incomplete replay phases')
    else:
        phases = json.loads((directory/'phases.json').read_text())
    names = [p['name'] for p in phases]
    if not phases or len(set(names)) != len(names):
        raise ValueError('phase names must be unique')
    records = read_records(raw, timeline, counter_mode)
    text = raw.decode('latin1')
    damaged = {kind: text.count('AppleHV benchmark '+kind+':') -
               sum(m[0] == kind for m in PERF.findall(text))
               for kind in ('gap','late')}
    damaged['swp'] = text.count('AppleHV heartbeat SWP:') - len(
        (SWP_COUNTER if counter_mode else SWP).findall(text))
    damaged['phase'] = text.count('AppleHV benchmark phase:')-len(marker_matches)
    return {'uart_sha256': hashlib.sha256(raw).hexdigest(),
            'clock_source': 'generic_counter' if counter_mode else 'host_uart_arrival',
            'damaged_uart_rows': damaged,
            'phases': {p['name']: summarize(records, p) for p in phases}}


def compare(off, on):
    if set(off['phases']) != set(on['phases']):
        raise ValueError('OFF/ON phase names must match')
    differences = {}
    for name in off['phases']:
        difference = {}
        for kind in ('gap', 'late', 'swp'):
            a, b = off['phases'][name][kind], on['phases'][name][kind]
            keys = ('mean_per_second', 'peak_per_second') if kind == 'swp' else ('sum_ms', 'mean_ms', 'max_ms')
            difference[kind] = {}
            for key in keys:
                if key in a and key in b:
                    difference[kind][key] = {'on_minus_off': b[key]-a[key],
                        'percent': (b[key]/a[key]-1)*100 if a[key] else None}
        differences[name] = difference
    return dict(off=off, on=on, differences=differences,
                counter_hz=FREQUENCY,
                limitations=['Replay preserves event order and minimum delays; CPU stalls can extend actions.',
                    'App/cache state and manual actions may differ between boots.',
                    'Manual host UART arrival timestamps include serial/buffering delay; replay uses counter timestamps.',
                    'Only buckets wholly inside each phase are compared.',
                    'Damaged/interleaved UART rows are counted and excluded; cumulative SWP totals bridge missing heartbeat rows.',
                    'Frame gaps measure completed scanout copies, including idle.',
                    'Timer lateness uses the nominal deadline sampled before arming.',
                    'QEMU SWP counts are not physical-phone trap measurements.'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--off', required=True)
    parser.add_argument('--on', required=True)
    args = parser.parse_args()
    print(json.dumps(compare(load_run(args.off), load_run(args.on)), indent=2))


if __name__ == '__main__':
    main()
