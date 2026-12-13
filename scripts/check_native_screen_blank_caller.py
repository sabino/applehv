"""Check the 4A102 SpringBoard dim-to-blank trace without firmware inputs."""

import argparse
import json
from pathlib import Path


# Return PCs in the original 4A102 SpringBoard image, from the innermost
# brightness caller outward. These are identifiers for a private trace, not
# code bytes, patch locations, or a universal firmware ABI.
DIM_CALL_CHAIN = (0x41318, 0x24408, 0x241A4, 0x24100)
BLANK_MASKS = {
    "0xc": "0x0", "0x7c": "0x80000007",
    "0x80": "0x80000007", "0x84": "0xff000000",
}


def check_trace(report: dict) -> dict:
    if not report.get("inputs_unchanged") or report.get("physical_pinephone_executed"):
        raise ValueError("capture did not preserve its private inputs")
    if report.get("gdb_exit_code") != 0 or report.get("qemu_exit_code") != 0:
        raise ValueError("capture did not exit cleanly")

    events = report.get("events", [])
    if not events:
        raise ValueError("no guest events")
    times = [event["elapsed_seconds"] for event in events]
    if any(after <= before for before, after in zip(times, times[1:])):
        raise ValueError("guest events are not ordered")

    null_index = next((i for i, event in enumerate(events)
                       if event.get("event") == "display.postcopy" and
                       int(event["selected_surface"], 16) == 0), None)
    if null_index is None:
        raise ValueError("no null-surface submission")
    blank = events[null_index]
    if blank.get("swap_flags") != BLANK_MASKS:
        raise ValueError("null submission has unexpected swap command")
    previous = next((event for event in reversed(events[:null_index])
                     if event.get("event") == "display.postcopy"), None)
    if previous is None or int(previous["selected_surface"], 16) == 0:
        raise ValueError("no visible submission before null")
    if blank["sequence"] <= previous["sequence"]:
        raise ValueError("display sequence did not advance")

    first_visible = next((event for event in events[:null_index]
                          if event.get("event") == "display.postcopy" and
                          int(event["selected_surface"], 16) != 0), None)
    calls = [event for event in events[:null_index]
             if event.get("event") == "LayerKit.screenBlanked" and
             int(event["r0"], 16) == 1 and
             first_visible is not None and
             event["elapsed_seconds"] > first_visible["elapsed_seconds"]]
    if not calls:
        raise ValueError("no screen-blank request after visible submission")
    call = calls[-1]
    frames = tuple(int(frame["returnpc"], 16)
                   for frame in call.get("user_frames", []))
    if frames[:len(DIM_CALL_CHAIN)] != DIM_CALL_CHAIN:
        raise ValueError("screen-blank caller is not the measured dim chain")

    return {
        "firmware_build": "4A102",
        "visible_sequence": previous["sequence"],
        "null_sequence": blank["sequence"],
        "blank_request_preceded_null": True,
        "springboard_dim_chain_present": True,
        "request_to_null_seconds": round(
            blank["elapsed_seconds"] - call["elapsed_seconds"], 6),
        "inputs_unchanged": True,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    args = parser.parse_args()
    print(json.dumps(check_trace(json.loads(args.report.read_text())), indent=2))


if __name__ == "__main__":
    main()
