#!/usr/bin/env python3
"""Add exact-hash native AppleM68Buttons/power hooks to private copies.

The original kernel, timer and physical media are never modified. The input
module occupies a verified empty timer region or an exact-build RAM slot. Every button, Z2 and optional
power cleanup hook is guarded by the exact kernel binding and image hashes.
"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from applehv.input_bindings import emit_input_header, verify_input_prefixes
from applehv.touch_bindings import verify_touch_prefixes
from applehv.native_bindings import select_bindings
from applehv.halt_bindings import select_halt_bindings, verify_halt_images, emit_halt_header
from applehv.hardware_trial import input_header as trial_header
from applehv.native_driver_regions import select_regions, virtual_slot
from scripts.patch_pinephone_xnu_watchdog_irq import thumb_branch
SOURCE = ROOT / "platform/native/pinephone-xnu-input"
TIMER_SHA = "c9dd0721339087000760fc57d469288de65aa58cd0e92ae2760458982f1a6112"
KERNEL_SHA = {
    "phone": "33f0920434172757aee01337f6dc0b95700dcacbd637752ff36c1296f96587ed",
    "qemu": "7e4c7cc2f82f3abb7370c150a1c04b956a11a6aabc6e620f00503afc323970d3",
}
TIMER_BASE = 0xC06D0000
INPUT_START = 0xC06D9400
INPUT_LIMIT = 0xC06E0000
VTABLE_START_VA = 0xC03AC4A4
ORIGINAL_START = 0xC03AB800
VTABLE_STATE_VA = 0xC03AC514
ORIGINAL_STATE = 0xC03AB38C
Z2_SETUP_VA = 0xC044677C
Z2_SETUP_PROLOGUE = bytes.fromhex("b0402de90040a0e1")
IMAGE_PROFILES = {
    "4A102": {
        "stock_sha256": "82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f",
        "module_sha256": TIMER_SHA, "kernel_sha256": KERNEL_SHA,
        "module_base": TIMER_BASE, "input_start": INPUT_START,
        "input_limit": INPUT_LIMIT,
    },
    "7E18": {
        "stock_sha256": "f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9",
        "module_sha256": "f74c4ccf258e7c972adad430983f4a2f4c7517f8fe2645a000fa0255868f23c1",
        "kernel_sha256": dict.fromkeys(("phone", "qemu"),
            "a76e5de5a61fad2b92a989d2c3cff2f92b0c2493bfb594a285a5098e28bef0fa"),
        "module_base": 0xc0800000, "input_start": 0xc0809000,
        "input_limit": 0xc0810000,
    },
}


def sha256(blob):
    return hashlib.sha256(blob).hexdigest()


def validate_empty_timer_region(timer, begin, end):
    if begin < 0 or end <= begin or end > len(timer) or any(timer[begin:end]):
        raise ValueError("input module timer region is not empty")


def patch_z2_setup_hook(kernel, target):
    """Preserve the pinned ARM prologue and enter our checked setup observer."""
    slot = Z2_SETUP_VA - 0xC0000000
    if kernel[slot:slot + 8] != Z2_SETUP_PROLOGUE:
        raise ValueError("Z2 event-source setup prologue differs")
    if target & 3 or not INPUT_START <= target < INPUT_LIMIT:
        raise ValueError("Z2 setup hook is outside the executable input slot")
    kernel[slot:slot + 8] = bytes.fromhex("04f01fe5") + target.to_bytes(4, "little")


def validate_battery_bindings(kernel):
    pins = json.loads((ROOT / "specs/guest/4a102-power-source-bindings.json").read_text())
    width = pins["entry_prefix_bytes"]
    for address, expected in pins["sha256_by_arm_even_address"].items():
        offset = int(address, 16) - 0xC0000000
        if sha256(kernel[offset:offset + width]) != expected:
            raise ValueError(f"battery binding prefix differs at {address}")


def build(args):
    build_name = getattr(args, "build", "4A102")
    image = IMAGE_PROFILES[build_name]
    profile = select_bindings(image["stock_sha256"], build_name)
    stock = getattr(args, "stock_kernel", None)
    if (stock is not None and sha256(stock.read_bytes()) != image["stock_sha256"] or
            build_name != "4A102" and stock is None):
        raise ValueError("the build requires its exact original Mach-O kernel")
    module_base = image["module_base"]
    input_start, input_limit = image["input_start"], image["input_limit"]
    region_table = getattr(args, 'native_region_plan', None)
    regions = None
    if region_table is not None:
        regions = select_regions(image['stock_sha256'], build_name, region_table)
        input_start, input_limit = virtual_slot(regions, 'input')
    input_binding = profile["input"]
    usb_budget = getattr(args, "usb_input_source_ma", 0)
    poweroff = getattr(args, "native_poweroff", False)
    halt_binding = None
    trial = getattr(args, 'hardware_trial_plan', None)
    trial_definitions = ''
    if trial is not None:
        if build_name != '7E18' or args.profile != 'phone' or not poweroff:
            raise ValueError('hardware trial requires the exact 7E18 phone halt lifecycle')
        trial_definitions = trial_header(json.loads(Path(trial).read_text()))
    restart_trace = getattr(args, 'restart_trace_plan', None)
    if restart_trace is not None:
        if build_name != '7E18' or args.profile != 'phone' or not poweroff:
            raise ValueError('restart trace requires the exact 7E18 phone halt lifecycle')
        from applehv.restart_trace import input_header as restart_header
        trial_definitions += restart_header(json.loads(Path(restart_trace).read_text()))
    if poweroff and (build_name != '7E18' or args.profile != 'phone' or
                     not args.native_battery or not usb_budget or
                     not args.touch_delivery or args.watchdog_recovery):
        raise ValueError('native poweroff requires the guarded 7E18 phone lifecycle')
    if usb_budget not in (0, 900) or usb_budget and (
            not args.native_battery or args.profile != "phone"):
        raise ValueError("the 900 mA source budget requires the native phone power adapter")
    vtable = int(input_binding["symbols"]["button_vtable"]["address"], 16)
    vtable_start = vtable + input_binding["hooks"]["button_start"]["slot"]
    original_start = int(input_binding["hooks"]["button_start"]["original"]["address"], 16)
    vtable_state = vtable + input_binding["hooks"]["button_state"]["slot"]
    original_state = int(input_binding["hooks"]["button_state"]["original"]["address"], 16)
    if build_name != "4A102" and args.watchdog_recovery:
        raise ValueError("this build keeps the sealed watchdog")
    if getattr(args, "camera_gate0", False) and (args.profile != "phone" or not args.native_battery):
        raise ValueError("camera Gate 0 requires the phone RSB/battery profile")
    if getattr(args, "camera_gate0", False) and (not args.camera_probe_va or args.camera_probe_va & 3):
        raise ValueError("camera Gate 0 requires a reviewed, ARM-aligned probe VA")
    camera_shutdown = getattr(args, "camera_shutdown_va", None)
    if camera_shutdown is not None and (
            not args.camera_gate0 or not usb_budget or camera_shutdown & 3 or
            not 0xc0000000 <= camera_shutdown < 0xe0000000):
        raise ValueError("camera shutdown requires the guarded camera and native power lifecycle")
    if args.native_battery and args.profile != "phone":
        raise ValueError("native battery requires the phone RSB profile")
    if args.battery_power_probe and not args.auto_wake_probe:
        raise ValueError("battery power probe requires the diagnostic wake pulse")
    if args.watchdog_test_panic and \
            (not args.watchdog_recovery or args.profile != "qemu"):
        raise ValueError("deliberate watchdog panic requires QEMU recovery")
    if args.watchdog_test_shutdown_stall and \
            (not args.watchdog_recovery or args.profile != "qemu"):
        raise ValueError("deliberate watchdog shutdown stall requires QEMU recovery")
    if args.touch_responder and not args.touch_gate0:
        raise ValueError("touch responder requires touch Gate 0 hooks")
    if args.touch_delivery and not args.touch_responder:
        raise ValueError("touch delivery requires the Z2 responder")
    if getattr(args, "touch_selftest", False) and (
            args.profile != "qemu" or not args.touch_delivery):
        raise ValueError("touch selftest requires the QEMU contact path")
    if input_binding["touch"]["logical_spi"] and args.touch_gate0 and not args.touch_delivery:
        raise ValueError("logical SPI requires the complete native contact backend")
    out = args.out.resolve(strict=False)
    if out.exists() or not out.is_relative_to((ROOT / "work").resolve()):
        raise ValueError("--out must be a new directory under work/")
    timer = bytearray(args.timer.read_bytes())
    kernel = bytearray(args.kernel.read_bytes())
    if len(timer) != 0x10000 or sha256(timer) != image["module_sha256"]:
        raise ValueError("timer does not match the pinned remote-reboot build")
    if sha256(kernel) != image["kernel_sha256"][args.profile]:
        raise ValueError("kernel does not match the pinned profile")
    if poweroff:
        if not getattr(args, 'poweroff_storage', None) or not getattr(args, 'poweroff_policy', None):
            raise ValueError('native poweroff requires its exact storage and CPU policy images')
        halt_binding = select_halt_bindings(image['stock_sha256'],build_name)
        verify_halt_images(halt_binding,kernel,args.poweroff_storage.read_bytes(),
                           args.poweroff_policy.read_bytes())
    verify_input_prefixes(profile, lambda address, length:
        kernel[address - 0xc0000000:address - 0xc0000000 + length],
        include_power=args.native_battery or bool(
            args.touch_gate0 and input_binding["touch"]["logical_spi"]),
        kernel_image_sha256=sha256(kernel))
    if args.touch_gate0:
        verify_touch_prefixes(profile, lambda address, length:
            kernel[address - 0xc0000000:address - 0xc0000000 + length])
    # Independent input must not grow the timer across storage/JPEG/AES/policy.
    begin = image['input_start'] - module_base
    end = image['input_limit'] - module_base
    validate_empty_timer_region(timer, begin, end)
    slot = vtable_start - 0xC0000000
    if kernel[slot:slot + 4] != original_start.to_bytes(4, "little"):
        raise ValueError("AppleM68Buttons start vtable entry differs")
    state_slot = vtable_state - 0xC0000000
    if kernel[state_slot:state_slot + 4] != original_state.to_bytes(4, "little"):
        raise ValueError("AppleM68Buttons state vtable entry differs")
    out.mkdir(parents=True)
    abi_header = out / "native_abi.h"
    abi_header.write_text(emit_input_header(profile) +
                          (emit_halt_header(halt_binding) if poweroff else '') +
                          trial_definitions)
    script = out / "input.ld"
    script.write_text(
        f"SECTIONS {{ . = 0x{input_start:x}; .text : {{ *(.text*) *(.rodata*) "
        "*(.data*) *(.bss*) } . = ALIGN(4); ahv_input_end = .; "
        "/DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) } }\n"
        f"ASSERT(ahv_input_end <= 0x{input_limit:x}, "
        '"native input module overflows reserved region")\n'
    )
    objects = []
    sources = [("native_start", "S"), ("native_buttons", "c"),
               ("physical_buttons", "c"), ("buttons", "c")]
    if args.touch_gate0:
        sources.extend((("twi0_probe", "c"), ("gt917s_config", "c"),
                        ("touch_spi_observe", "S")))
        if input_binding["touch"]["logical_spi"]:
            sources.append(("native_spi", "c"))
    if args.touch_responder:
        sources.append(("z2_spi", "c"))
    if args.touch_delivery:
        sources.extend((("goodix", "c"), ("mt44", "c"),
                        ("touch_bridge", "c"), ("touch_mem", "S")))
    if args.native_battery:
        sources.extend((("axp803_battery", "c"), ("battery_native", "c")))
        if not args.touch_delivery:
            sources.extend((("goodix", "c"), ("mt44", "c"), ("touch_bridge", "c"),
                            ("touch_mem", "S")))
    if usb_budget:
        sources.extend((("usb_input", "c"), ("native_shutdown", "S")))
    if poweroff:
        sources.extend((("poweroff", "c"), ("native_halt", "S")))
    for name, suffix in sources:
        obj = out / f"{name}.o"
        flags = ["-DAHV_QEMU_ONLY=1"] if args.profile == "qemu" else []
        if args.native_battery and name == "native_buttons":
            flags.append("-DAHV_NATIVE_BATTERY=1")
        if usb_budget and name == "native_buttons":
            flags.append(f"-DAHV_USB_INPUT_SOURCE_MA={usb_budget}")
        if args.camera_gate0 and name == "native_buttons":
            flags.extend(("-DAHV_CAMERA_GATE0=1",
                          f"-DAHV_CAMERA_PROBE_VA={args.camera_probe_va}"))
            if camera_shutdown is not None:
                flags.append(f"-DAHV_CAMERA_SHUTDOWN_VA={camera_shutdown}")
        if args.auto_wake_probe and name == "native_buttons":
            flags.append("-DAHV_AUTO_WAKE_PROBE=1")
        if args.battery_power_probe and name == "native_buttons":
            flags.append("-DAHV_BATTERY_POWER_PROBE=1")
        if args.touch_gate0 and name == "native_buttons":
            flags.append("-DAHV_TOUCH_GATE0=1")
        if args.touch_responder and name == "native_buttons":
            flags.append("-DAHV_TOUCH_RESPONDER=1")
        if args.touch_delivery and name == "native_buttons":
            flags.append("-DAHV_TOUCH_DELIVERY=1")
        if getattr(args, "touch_selftest", False) and name == "native_buttons":
            flags.append("-DAHV_TOUCH_SELFTEST=1")
        if args.watchdog_recovery and name == "native_buttons":
            flags.extend(("-DAHV_WDOG_RECOVERY=1",
                          "-DAHV_REBOOT_STATUS_VA=0xc06d8fc8"))
        if args.watchdog_test_panic and name == "native_buttons":
            flags.append("-DAHV_WDOG_TEST_PANIC=1")
        if args.watchdog_test_shutdown_stall and name == "native_buttons":
            flags.append("-DAHV_WDOG_TEST_SHUTDOWN_STALL=1")
        subprocess.run([
            "clang", "--target=armv8a-none-eabi", "-mcpu=cortex-a53",
            "-marm" if name in ("native_buttons", "native_spi") or suffix == "S" else "-mthumb",
            "-Os", "-ffreestanding", "-fno-builtin", "-fno-pic",
            "-mfloat-abi=soft",
            "-fno-stack-protector", "-fno-unwind-tables", "-fno-exceptions",
            "-ffixed-r9",
            "-include", str(abi_header),
            *flags,
            "-c", str(SOURCE / f"{name}.{suffix}"), "-o", str(obj),
        ], check=True)
        objects.append(obj)
    elf = out / "native_buttons.elf"
    subprocess.run(["ld.lld", "-T", str(script), "--entry=ahv_native_button_start",
                    *map(str, objects), "-o", str(elf)], check=True)
    binary = out / "native_buttons.bin"
    subprocess.run(["llvm-objcopy", "-O", "binary", str(elf), str(binary)],
                   check=True)
    symbols = {}
    for line in subprocess.check_output(["llvm-nm", "-an", str(elf)],
                                        text=True).splitlines():
        parts = line.split()
        if len(parts) == 3:
            symbols[parts[2]] = int(parts[0], 16)
    start = symbols["ahv_native_button_start"]
    if start & 3 or not input_start <= start < input_limit:
        raise ValueError("invalid ARM-state start entry")
    payload = binary.read_bytes()
    if len(payload) > input_limit - input_start:
        raise ValueError("input module too large")
    if regions is None:
        timer[begin:begin + len(payload)] = payload
    kernel[slot:slot + 4] = start.to_bytes(4, "little")
    kernel[state_slot:state_slot + 4] = symbols["ahv_native_button_state"].to_bytes(4, "little")
    touch_changes = []
    if args.touch_gate0:
        touch = input_binding["touch"]
        for hook in touch["entry_hooks"]:
            original = int(hook["original"]["address"], 16)
            address = original & ~1
            offset = address - 0xc0000000
            target = symbols[hook["target"]]
            if not input_start <= (target & ~1) < input_limit:
                raise ValueError("touch hook is outside the executable input slot")
            if hook["kind"].startswith("thumb-"):
                kernel[offset:offset + 4] = thumb_branch(address, target | 1)
            else:
                if target & 3:
                    raise ValueError("touch ARM hook has a Thumb target")
                kernel[offset:offset + 8] = bytes.fromhex("04f01fe5") + target.to_bytes(4, "little")
            touch_changes.append(dict(address=hex(address), target=hook["target"], kind=hook["kind"]))
        for hook in touch["pointer_hooks"]:
            if hook["target"].endswith("_probe") and not args.touch_delivery:
                continue
            address = int(hook["address"], 16)
            offset = address - 0xc0000000
            target = symbols[hook["target"]]
            if hook["target"] in ("ahv_touch_spi_transfer_entry", "ahv_touch_spi_wrapper_entry"):
                target |= 1
            kernel[offset:offset + 4] = target.to_bytes(4, "little")
            touch_changes.append(dict(address=hex(address), target=hook["target"], kind="pointer"))
    if usb_budget:
        boot = int(profile["power"]["symbols"]["shutdown"]["address"], 16) & ~1
        offset = boot - 0xc0000000
        saved = profile["power"]["shutdown_saved_register"]
        expected = bytes.fromhex("f0b5") + (0x4606 | (saved << 3)).to_bytes(2, "little")
        if kernel[offset:offset + 4] != expected:
            raise ValueError("BSD shutdown prologue differs from the reviewed register replay")
        kernel[offset:offset + 4] = thumb_branch(boot, symbols["ahv_input_shutdown_entry"])
    if poweroff:
        halt=halt_binding['symbols']['halt_restart']['address'] & ~1
        offset=halt-0xc0000000
        if kernel[offset:offset+4] != thumb_branch(halt,halt_binding['symbols']['restart']['address']):
            raise ValueError('native halt must retain the verified CPU restart dispatcher')
        kernel[offset:offset+4]=thumb_branch(halt,symbols['ahv_input_halt_entry'])
    (out / "timer.bin").write_bytes(timer)
    (out / "kernel.bin").write_bytes(kernel)
    report = {
        "profile": args.profile,
        "build": build_name,
        "original_kernel_sha256": image["stock_sha256"],
        "binding_header_sha256": sha256(abi_header.read_bytes()),
        "adapter_source_sha256": {f"{name}.{suffix}": sha256(
            (SOURCE / f"{name}.{suffix}").read_bytes()) for name, suffix in sources},
        "timer_input_sha256": image["module_sha256"],
        "kernel_input_sha256": image["kernel_sha256"][args.profile],
        "timer_output_sha256": sha256(timer),
        "kernel_output_sha256": sha256(kernel),
        "vtable_start_va": hex(vtable_start),
        "original_start": hex(original_start),
        "vtable_state_va": hex(vtable_state),
        "original_state": hex(original_state),
        "native_state": hex(symbols["ahv_native_button_state"]),
        "native_start": hex(start),
        "camera_gate0": args.camera_gate0,
        "camera_shutdown_va": hex(camera_shutdown) if camera_shutdown is not None else None,
        "hardware_trial_plan_sha256": (sha256(Path(trial).read_bytes()) if trial is not None else None),
        "restart_trace_plan_sha256": (sha256(Path(restart_trace).read_bytes()) if restart_trace is not None else None),
        "native_poweroff": poweroff,
        "native_poweroff_hook": hex(symbols['ahv_input_halt_entry']|1) if poweroff else None,
        "native_poweroff_binding": halt_binding,
        "z2_setup_hook": (hex(symbols.get("ahv_z2_driver_setup_entry",
                                         symbols.get("ahv_z2_logical_setup", 0)))
                          if args.touch_gate0 else None),
        "touch_changes": touch_changes,
        "test_keys_va": hex(symbols["ahv_test_keys"]),
        "start_enter_count_va": hex(symbols["ahv_start_enter_count"]),
        "original_returned_va": hex(symbols["ahv_start_original_returned"]),
        "ready_values_va": hex(symbols["ahv_ready_values"]),
        "start_args_va": hex(symbols["ahv_start_args"]),
        "start_stage_va": hex(symbols["ahv_start_stage"]),
        "module_bytes": len(payload),
        "module_start": hex(input_start),
        "module_limit": hex(input_limit),
        "module_placement": 'standalone' if regions else 'timer-tail',
        "native_region_plan_sha256": sha256(Path(region_table).read_bytes()) if regions else None,
        "module_payload_sha256": sha256(payload),
        "usb_input_source_ma": usb_budget,
        "usb_input_shutdown_hook": (hex(symbols["ahv_input_shutdown_entry"] | 1)
                                      if usb_budget else None),
        "auto_wake_probe": args.auto_wake_probe,
        "battery_power_probe": args.battery_power_probe,
        "touch_gate0": args.touch_gate0,
        "touch_responder": args.touch_responder,
        "touch_delivery": args.touch_delivery,
        "touch_selftest": getattr(args, "touch_selftest", False),
        "watchdog_recovery": args.watchdog_recovery,
        "watchdog_test_panic": args.watchdog_test_panic,
        "watchdog_test_shutdown_stall": args.watchdog_test_shutdown_stall,
    }
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    (out / "symbols.json").write_text(json.dumps(symbols, indent=2) + "\n")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", choices=IMAGE_PROFILES, default="4A102")
    parser.add_argument("--stock-kernel", type=Path,
                        help="exact original Mach-O; required for a new kernel build")
    parser.add_argument("--native-region-plan", type=Path,
                        help="exact 7E18 standalone input reservation; requires matching bootargs and loads")
    parser.add_argument("--timer", type=Path, required=True)
    parser.add_argument("--kernel", type=Path, required=True)
    parser.add_argument("--profile", choices=KERNEL_SHA, required=True)
    parser.add_argument("--native-battery", action="store_true",
                        help="publish read-only AXP803 state through IOPMPowerSource")
    parser.add_argument("--native-poweroff", action="store_true",
                        help="exact 7E18 PEHaltRestart(0), drained AXP803 poweroff")
    parser.add_argument("--poweroff-storage", type=Path)
    parser.add_argument("--poweroff-policy", type=Path)
    parser.add_argument("--usb-input-source-ma", type=int, choices=(0, 900), default=0,
                        help="explicit independently reviewed source budget; enables the guarded trial")
    parser.add_argument("--camera-gate0", action="store_true",
                        help="one rear OV5640 identity read with restored power/clock state")
    parser.add_argument("--camera-probe-va", type=lambda v: int(v, 0),
                        help="separately linked original camera module ARM entry")
    parser.add_argument("--camera-shutdown-va", type=lambda v: int(v, 0),
                        help="camera service gate cleanup before BSD unmount and PMIC cleanup")
    parser.add_argument("--hardware-trial-plan", type=Path,
                        help="temporary unpublished USB/MPU trial; continues normal boot after cleanup")
    parser.add_argument("--restart-trace-plan", type=Path,
                        help="explicit private one-shot BSD restart trace; normal profiles omit it")
    parser.add_argument("--auto-wake-probe", action="store_true",
                        help="one diagnostic HID Power tap after 1500 button polls")
    parser.add_argument("--battery-power-probe", action="store_true",
                        help="read-only AXP803 battery current samples around the wake pulse")
    parser.add_argument("--touch-gate0", action="store_true",
                        help="one read-only AXP803/TWI0/GT917S diagnostic probe")
    parser.add_argument("--touch-responder", action="store_true",
                        help="answer the pinned Z2 synchronous ACK poll")
    parser.add_argument("--touch-delivery", action="store_true",
                        help="poll GT917S contacts and signal the original Z2 frame source")
    parser.add_argument("--touch-selftest", action="store_true",
                        help="QEMU-only bounded contact down/up through the original Z2 client")
    parser.add_argument("--watchdog-recovery", action="store_true",
                        help="arm maximum-interval A64 WDOG0 from the button poller")
    parser.add_argument("--watchdog-test-panic", action="store_true",
                        help="QEMU-only deliberate undefined instruction after 10 s")
    parser.add_argument("--watchdog-test-shutdown-stall", action="store_true",
                        help="QEMU-only simulated BSD shutdown stall after 10 s")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        print(json.dumps(build(args), indent=2))
    except (ValueError, subprocess.CalledProcessError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
