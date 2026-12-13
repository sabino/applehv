#!/usr/bin/env python3
"""Check a raw AHV1 SRAM journal for the bounded XNU console milestone.

This reads a host file only. It cannot establish physical execution, watchdog
recovery, an OS boot, or any behavior after the final committed record.
"""

import argparse
import json
from pathlib import Path
import stat

from decode_pinephone_sram_boot_log import (CAPACITY, NEW_SRAM_ADDRESS, decode)


def check(data: bytes) -> dict:
    log = decode(data, journal_address=NEW_SRAM_ADDRESS)
    events = log["events"]
    header = log["header"]
    stages = [(index, event["payload"]) for index, event in enumerate(events)
              if event["kind"] == 1]
    errors = []
    if (header["wrap_count"] != 0 or header["expected_wrap_count"] != 0 or
            not 0 < header["next_seq"] < CAPACITY or
            log["live_sequence_start"] != 0 or
            log["older_records_outside_window"] != 0):
        errors.append("journal is empty, full, or wrapped")
    if log["missing_slots"] or log["partial_slots"] or len(events) != header["next_seq"]:
        errors.append("journal has a missing or partial committed record")

    # Earlier initializer stages are allowed. From the handoff onward only
    # the first console, optional ordered diagnostics, and guard stage belong
    # to this bounded milestone.
    handoffs = [index for index, stage in stages if stage == 100]
    firsts = [index for index, stage in stages if stage == 101]
    guards = [index for index, stage in stages if stage == 102]
    first_index = guard_index = None
    if len(handoffs) != 1 or len(firsts) != 1 or len(guards) != 1:
        errors.append("expected exactly one handoff, first-console and guard stage")
    else:
        handoff_index, first_index, guard_index = (handoffs[0], firsts[0], guards[0])
        sequence = [stage for index, stage in stages if index >= handoff_index]
        allowed = [prefix + [101] + diagnostics + [102]
                   for prefix in ([100], [100, 110, 111],
                                  [100, 110, 111, 113, 112])
                   for diagnostics in ([], [105], [106], [105, 106])]
        if (not handoff_index < first_index < guard_index or
                sequence not in allowed or
                stages[-1] != (guard_index, 102)):
            errors.append("handoff/console/guard stages are out of order")

    console_count = (sum(event["kind"] == 2
                         for event in events[first_index + 1:guard_index])
                     if first_index is not None and guard_index is not None and
                     first_index < guard_index else 0)
    if console_count < 1:
        errors.append("no console byte between first-console and guard stages")

    statuses = None
    if guard_index is None:
        errors.append("guard status tuple is unavailable")
    else:
        tail = events[guard_index + 1:]
        if len(tail) != 5 or any(event["kind"] != 3 for event in tail):
            errors.append("guard stage must have exactly five immediate status records")
        else:
            statuses = [event["status"] for event in tail]
            guard, irq, clock_returns, failure, ready = statuses
            if (guard != 1 or irq < 1 or clock_returns != irq or
                    failure != 0 or ready != 1):
                errors.append("guard/IRQ/clock/failure/ready tuple does not match")
    if header["latest_stage"] != 102:
        errors.append("journal latest stage is not the guard milestone")

    return {
        "schema_version": 1,
        "kind": "pinephone-xnu-first-console-evidence",
        "passed": not errors,
        "raw_dump_sha256": log["dump_sha256"],
        "journal_address": hex(NEW_SRAM_ADDRESS),
        "journal_next_seq": header["next_seq"],
        "journal_wrap_count": header["wrap_count"],
        "latest_stage": header["latest_stage"],
        "stages": [stage for _, stage in stages],
        "console_bytes_between_markers": console_count,
        "guard_status_tuple": statuses,
        "errors": errors,
        "physical_execution_inferred": False,
        "recovery_assessed": False,
        "os_boot_inferred": False,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dump", type=Path, required=True,
                        help="raw 4096-byte AHV1 dump read from SRAM PA 0x12000")
    parser.add_argument("--out", type=Path,
                        help="new report JSON file; otherwise print to stdout")
    args = parser.parse_args()
    try:
        if args.dump.is_symlink() or not stat.S_ISREG(args.dump.stat().st_mode):
            raise ValueError("Dump must be a regular non-symlink file")
        report = check(args.dump.read_bytes())
        output = json.dumps(report, indent=2) + "\n"
        if args.out:
            with args.out.open("x") as stream:
                stream.write(output)
        else:
            print(output, end="")
        return 0 if report["passed"] else 1
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    raise SystemExit(main())
