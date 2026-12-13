#!/usr/bin/env python3
"""Decode UART snapshots or compare two firmware handoffs; no device access."""
import argparse
import json
from pathlib import Path
import sys
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.firmware_handoff import parse_capture, compare


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest='action', required=True)
    read = sub.add_parser('read'); read.add_argument('--uart', type=Path, required=True)
    read.add_argument('--loader', required=True); read.add_argument('--out', type=Path, required=True)
    diff = sub.add_parser('diff')
    diff.add_argument('--before', type=Path, required=True)
    diff.add_argument('--after', type=Path, required=True)
    diff.add_argument('--out', type=Path, required=True)
    a = p.parse_args(); out = a.out.resolve()
    if out.exists() or not out.is_relative_to((ROOT / 'work').resolve()):
        p.error('Output must be a new path inside work/')
    result = parse_capture(a.uart.read_bytes(), a.loader) if a.action == 'read' else \
        compare(json.loads(a.before.read_text()), json.loads(a.after.read_text()))
    out.write_text(json.dumps(result, indent=2) + '\n')
    print(f'{a.action} complete: {out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
