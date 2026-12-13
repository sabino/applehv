#!/usr/bin/env python3
"""Build a guarded legacy production timer; never stage or access a device."""
import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.legacy_runtime_watchdog import TABLE, digest, production_timer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profile', choices=('m68ap', 'n45ap'), required=True)
    parser.add_argument('--kernel', type=Path, required=True)
    parser.add_argument('--timer', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    if not args.out.resolve().is_relative_to(ROOT / 'work'):
        raise ValueError('Output must be a new private work directory')
    if args.out.exists():
        raise FileExistsError(args.out)
    kernel, timer = args.kernel.read_bytes(), args.timer.read_bytes()
    result, changes = production_timer(args.profile, kernel, timer)
    args.out.mkdir(parents=True)
    (args.out / 'timer.bin').write_bytes(result)
    sources = [Path(__file__).relative_to(ROOT), TABLE.relative_to(ROOT),
               Path('applehv/legacy_runtime_watchdog.py')]
    report = dict(passed=True, profile=args.profile, production=True,
                  physical_executed=False, device_access=False,
                  boot_runtime_watchdog_arm=False,
                  prepared_reset_mapping_preserved=True,
                  kernel_input_sha256=digest(kernel),
                  timer_input_sha256=digest(timer), timer_sha256=digest(result),
                  changed_original_stores=changes,
                  source_sha256={str(p): digest((ROOT / p).read_bytes())
                                 for p in sources})
    (args.out / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
