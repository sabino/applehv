#!/usr/bin/env python3
"""Decode a retained 4 KiB PinePhone NuttX SRAM boot journal dump.

The decoder reads a host file only. It does not contact FEL, the phone, or
storage. A record is accepted solely when its commit word matches its live
sequence number; a torn or overwritten slot is reported without an event.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct


DUMP_SIZE = 4096
HEADER_SIZE = 32
RECORD_SIZE = 8
CAPACITY = (DUMP_SIZE - HEADER_SIZE) // RECORD_SIZE
MAGIC = 0x31564841  # Little-endian bytes AHV1
VERSION = 1
OLD_SRAM_ADDRESS = 0x28000
NEW_SRAM_ADDRESS = 0x12000
SUPPORTED_SRAM_ADDRESSES = (NEW_SRAM_ADDRESS, OLD_SRAM_ADDRESS)
# Keep old CLI/report interpretation stable; new physical captures select A1.
DEFAULT_SRAM_ADDRESS = OLD_SRAM_ADDRESS
KIND_STAGE = 1
KIND_CONSOLE = 2
KIND_RETURN_STATUS = 3
STAGE_NAMES = {
    1: "real_start_header", 2: "data_initialized", 3: "el1_before_c",
    4: "chip_boot_enter", 5: "mmu_init_return",
    6: "board_initialize_return", 7: "early_serial_begin",
    8: "early_serial_return", 9: "chip_boot_exit",
    10: "board_late_initialize_enter", 11: "pinephone_bringup_enter",
    12: "fb_register_begin", 13: "fb_register_return",
    14: "test_pattern_begin", 15: "test_pattern_return",
    16: "backlight_begin", 17: "backlight_return",
    18: "tcon0_init_begin", 19: "tcon0_init_return",
    20: "panel_reset_low_begin", 21: "panel_reset_low_return",
    22: "pmic_init_begin", 23: "pmic_init_return",
    24: "delay_15ms_first_begin", 25: "delay_15ms_first_return",
    26: "dsi_enable_begin", 27: "dsi_enable_return",
    28: "dphy_enable_begin", 29: "dphy_enable_return",
    30: "panel_reset_high_begin", 31: "panel_reset_high_return",
    32: "delay_15ms_second_begin", 33: "delay_15ms_second_return",
    34: "st7703_panel_init_begin", 35: "st7703_panel_init_return",
    36: "dsi_start_begin", 37: "dsi_start_return",
    38: "display_engine_init_begin", 39: "display_engine_init_return",
    40: "delay_160ms_begin", 41: "delay_160ms_return",
    42: "render_framebuffers_begin", 43: "render_framebuffers_return",
    44: "rsb_begin", 45: "rsb_return",
    46: "pmic_id_begin", 47: "pmic_id_return",
    48: "pmic_id_accepted",
    49: "pll_status_prior", 50: "pll_status_immediate",
    51: "pll_status_timeout",
    52: "ccu_security_before_el3", 53: "ccu_security_after_el3",
    54: "r_prcm_apb0_gate_before_backlight",
    55: "r_prcm_apb0_reset_before_backlight",
    56: "pl8_15_mux_before_backlight",
    57: "pl8_15_mux_after_backlight",
    58: "r_pwm_control_after_backlight",
    59: "r_pwm_period_after_backlight",
    60: "pl10_mux_after_render",
    61: "r_pwm_control_after_render",
    62: "ph10_data_after_render",
    63: "tcon_global_control_after_render",
    64: "tcon0_control_after_render",
    65: "de_mixer_control_after_render",
    66: "ui_channel1_base_after_render",
    67: "framebuffer_base_after_render",
    68: "framebuffer_first_pixel_after_render",
    69: "framebuffer_middle_pixel_after_render",
    70: "framebuffer_last_pixel_after_render",
    71: "framebuffer_text_begin", 72: "framebuffer_text_complete",
    73: "aarch64_handoff_ready",
    80: "aarch32_display_entry", 81: "aarch32_descriptor_accepted",
    82: "aarch32_frame_one_complete", 83: "aarch32_frame_two_complete",
    84: "aarch32_handoff_rejected",
    90: "aarch32_ns_timer_entry", 91: "nonsecure_gic_before",
    92: "nonsecure_gic_configured", 93: "nonsecure_timer_irq",
    94: "nonsecure_timer_pass", 95: "nonsecure_timer_fail",
    96: "secure_timer_group_setup", 97: "nonsecure_timer_retired",
    100: "aarch32_kernel_handoff", 101: "xnu_first_console",
    102: "xnu_guard_matched", 104: "aarch32_kernel_handoff_rejected",
    105: "xnu_first_serial_return", 106: "xnu_first_video_return",
    110: "xnu_entry_checkpoint", 111: "xnu_before_tlbi_checkpoint",
    112: "xnu_virtual_arm_init_entry", 113: "early_journal_mapping_ready",
    114: "early_low_journal_mapping_removed", 115: "xnu_early_globals_ready",
    116: "xnu_cpu_bootstrap_ready",
    117: "xnu_before_arm_vm_init", 118: "xnu_arm_vm_init_returned",
    119: "early_journal_mapping_rejected",
}


def signed24(value: int) -> int:
    return value - (1 << 24) if value & (1 << 23) else value


def decode(data: bytes, *, journal_address: int = DEFAULT_SRAM_ADDRESS) -> dict:
    if journal_address not in SUPPORTED_SRAM_ADDRESSES:
        raise ValueError("Unsupported SRAM journal address")
    if len(data) != DUMP_SIZE:
        raise ValueError(f"Expected exactly {DUMP_SIZE} SRAM bytes")
    (magic, version, capacity, next_seq, wrap_count, latest_stage,
     reserved, header_bytes) = struct.unpack_from("<8I", data)
    if magic != MAGIC:
        raise ValueError("Invalid AHV1 journal magic")
    if version != VERSION or capacity != CAPACITY or header_bytes != HEADER_SIZE:
        raise ValueError("Unsupported journal version, capacity or header size")
    if reserved != 0:
        raise ValueError("Journal reserved header word is nonzero")
    if next_seq == 0xFFFFFFFF:
        raise ValueError("Journal sequence would wrap a commit word to zero")

    computed_wrap = next_seq // CAPACITY
    # The producer writes next_seq before wrap_count. A watchdog at that exact
    # boundary can leave wrap_count one update behind; do not reject it.
    possible_wraps = {computed_wrap}
    if next_seq and next_seq % CAPACITY == 0:
        possible_wraps.add(computed_wrap - 1)
    if wrap_count not in possible_wraps:
        raise ValueError("Journal wrap_count is inconsistent with next_seq")

    live_start = max(0, next_seq - CAPACITY)
    events = []
    missing = []
    partial = []
    stages = []
    console = bytearray()
    returns = []
    for seq in range(live_start, next_seq):
        slot = seq % CAPACITY
        event_word, commit = struct.unpack_from("<II", data,
                                                  HEADER_SIZE + slot * RECORD_SIZE)
        if commit != seq + 1:
            item = {"seq": seq, "slot": slot, "expected_commit": seq + 1,
                    "observed_commit": commit}
            if commit == 0 and event_word != 0:
                partial.append(item)
            else:
                missing.append(item)
            continue

        kind = event_word >> 24
        payload = event_word & 0xFFFFFF
        item = {"seq": seq, "slot": slot, "kind": kind, "payload": payload}
        if kind == KIND_STAGE:
            name = STAGE_NAMES.get(payload)
            item.update(type="stage", stage_name=name)
            stages.append({"seq": seq, "stage": payload, "name": name})
        elif kind == KIND_CONSOLE:
            if payload > 0xFF:
                raise ValueError(f"Console payload exceeds one byte at seq {seq}")
            item.update(type="console", byte=payload)
            console.append(payload)
        elif kind == KIND_RETURN_STATUS:
            status = signed24(payload)
            item.update(type="return_status", status=status)
            returns.append({"seq": seq, "status": status})
        else:
            raise ValueError(f"Unknown committed event kind {kind} at seq {seq}")
        events.append(item)

    return {
        "schema_version": 1,
        "kind": "pinephone-nuttx-sram-boot-journal",
        "sram_address": hex(journal_address),
        "dump_size": DUMP_SIZE,
        "dump_sha256": hashlib.sha256(data).hexdigest(),
        "header": {"magic": "AHV1", "version": version,
                   "capacity": capacity, "next_seq": next_seq,
                   "wrap_count": wrap_count,
                   "expected_wrap_count": computed_wrap,
                   "latest_stage": latest_stage,
                   "latest_stage_name": STAGE_NAMES.get(latest_stage),
                   "header_bytes": header_bytes},
        "live_sequence_start": live_start,
        "live_sequence_end_exclusive": next_seq,
        "older_records_outside_window": live_start,
        "events": events,
        "stages": stages,
        "latest_stage_observed": stages[-1]["stage"] if stages else None,
        "latest_stage_observed_name": stages[-1]["name"] if stages else None,
        "console_bytes_hex": console.hex(),
        "console_text": console.decode("utf-8", errors="replace"),
        "return_statuses": returns,
        "missing_slots": missing,
        "partial_slots": partial,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dump", required=True, type=Path,
                        help="exactly 4096 host bytes read from selected SRAM PA")
    parser.add_argument("--journal-address", choices=("0x12000", "0x28000"),
                        default="0x28000",
                        help="source PA; old 0x28000 remains default for prior reports")
    parser.add_argument("--out", type=Path,
                        help="new JSON output file; otherwise print to stdout")
    args = parser.parse_args()
    try:
        report = decode(args.dump.read_bytes(),
                        journal_address=int(args.journal_address, 16))
        output = json.dumps(report, indent=2) + "\n"
        if args.out:
            with args.out.open("x") as stream:
                stream.write(output)
        else:
            print(output, end="")
    except (OSError, ValueError) as error:
        parser.error(str(error))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
