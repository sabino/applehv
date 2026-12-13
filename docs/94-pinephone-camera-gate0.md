# 94. PinePhone rear-camera Gate 0

1 October 2026. AHV-027 passes its identity acceptance gate. Power/clock bring-up and
sensor identity are the scope. CSI capture, sensor stream configuration and
the Apple frame bridge are not implemented. The physical read reports
`id=5640 error=0 restored=1 restore_error=0`; clean reboot, storage integrity
and restoration of the accepted home-screen profile pass.

## Primary-source plan

[libmegapixels PinePhone configuration](https://gitlab.com/megapixels-org/libmegapixels/-/blob/master/config/pine64,pinephone.conf) identifies the rear OV5640 and sun6i CSI pipeline.
[Linux v6.12 OV5640](https://github.com/torvalds/linux/blob/v6.12/drivers/media/i2c/ov5640.c) supplies chip-ID registers, reset address `0x3c`, register-index/read transfers and power-up timing: clock, rails, reset/powerdown, then at least 5 ms, 1 ms and 20 ms at the corresponding transitions. Gate 0 omits the driver's sensor standby/address/mode writes. No sensor register value is written.

The running Jumpdrive tree, exported read-only and hash-pinned in private evidence, declares GPIO SCCB on PE12/PE13 (3 us half-period), front PE16/PE17 controls, rear PD3 active-low reset and PC0 active-high powerdown. GPIO flags require open-drain control: low is an output with a zero latch; high releases the input to external pull-ups. Both cameras share the bus; front reset is held low during the rear identity read. Its declared `0x4c` address is the Linux relocated address, not the reset address used here.

[PINE64 v1.2a schematic](https://files.pine64.org/doc/PinePhone/PinePhone%20v1.2a%20Released%20Schematic.pdf), sheet 10, confirms wiring and external pull-ups. Its DOVDD/ALDO1 2.8 V annotation conflicts with the running Linux tree and mainline PinePhone configuration, which use ALDO1 1.8 V; this probe uses the Linux voltage. DLDO3 is AVDD 2.8 V and ELDO3 is DVDD 1.8 V. The two camera privacy switches remain physical controls.

[Linux AXP803 regulator table](https://github.com/torvalds/linux/blob/v6.12/drivers/regulator/axp20x-regulator.c) and [MFD register definitions](https://github.com/torvalds/linux/blob/v6.12/include/linux/mfd/axp20x.h) establish voltage selectors and enable bits: ALDO1 `0x28` low five bits = 11, DLDO3 `0x17` = 21, ELDO3 `0x1b` = 22; `0x12` bits 5/2 enable DLDO3/ELDO3 and `0x13` bit 5 enables ALDO1. Other bits are preserved. Already-enabled rails with conflicting voltage are rejected before any writes.

[Linux A64 clock driver](https://github.com/torvalds/linux/blob/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c) defines MCLK at CCU `0x134`, divisor bits 0..4, source bits 8..10 and gate bit 15. Oscillator parent with divisor one supplies 24 MHz. [A64 pinctrl](https://github.com/torvalds/linux/blob/v6.12/drivers/pinctrl/sunxi/pinctrl-sun50i-a64.c) assigns PE1 function 2 to CSI clock. Capture gates, reset, DMA and CSI controller registers are untouched.

## Original implementation and placement

The probe snapshots owned PMIC and GPIO/clock fields before writes, uses bounded I2C/delay loops, reads each ID byte separately, and restores all owned masks on success or failure with readback. GPIO DAT readback compares outputs only, because inputs report pad levels rather than saved output-latch state. Restore failures remain explicit errors. The existing 40 ms thread-call poller calls it once at poll 350; its documented power-up waits extend that one thread call by roughly 26 ms. The watchdog IRQ remains independent.

The input slot has little spare space. A separately linked original module occupies the unused tail of the reserved audio slot, beginning at `0xc06b2000`; the original audio prefix is preserved. The compact poller call passes its existing mapper, RSB page and print function. Private integration checks every relocated input hook and the three watchdog literal references. Firmware and derived profile files remain under ignored work paths. The probe uses the stock M68 hardware profile; the separately accepted home-screen candidate is retained for rollback.

## Build and host checks

The standalone builder takes only original source files, refuses an existing
output directory, checks the ARM entry and slot limit, rejects unresolved
symbols and records source/binary hashes. It does not stage or boot a phone:

```sh
python3 scripts/build_pinephone_camera_probe.py \
  --out work/camera-probe-example --base 0xc06b2000 --limit 0xc06bc000
```

The input builder's optional `--camera-gate0 --camera-probe-va <entry>` flags
require the phone RSB/native-battery profile. The address must come from the
separate module's build report; linking the poller alone does not load that
module. Placement and paired input references are checked separately.

The host sensor model tests the complete two-byte read, NACK, stuck-clock
timeout, wrong ID, minimum waits, power-write failures and restoration,
delay failure, permanent restoration failure, conflicting enabled-rail
voltage and invalid arguments. Cross-build tests check source isolation,
slot bounds and refusal to overwrite. The full source suite passes 37 CTests
and 462 Python tests. Host modeling and compilation are distinct from the
physical UART evidence below.

## Physical acceptance and restored baseline

UART reports exactly:

```text
AppleHV camera gate0: bus=gpio-PE12-PE13 address=3c id=5640 error=0 stage=5 restored=1 restore_error=0 mclk_hz=24000000 capture=0 sensor_value_writes=0
AppleHV camera gate0: pmic_before=0b/15/16/d9/e8 pmic_after=0b/15/16/d9/e8
```

The probe completes at 21.5 seconds after the host boot command. The user
briefly checks the phone, then requests continuation. The temporary stock
profile shows the iTunes activation screen; it is not the accepted home-screen
candidate and does not provide a Camera app preview. Reboot is requested at
177.7 seconds; BSD shutdown begins at 179.6, `MACH Reboot` appears at 180.6,
and Jumpdrive recovery at 197.2. No panic, queue-full or storage-request-failed
marker is recorded.

Complete read-only M68 recovery copies verify the unchanged root. The guest's
writable data changes to SHA-256
`06d0cec36b73aea18919ed3b5dd11b01f16a381a8eb2e9efaf0d0d2be8e4d975`,
retains its clean bit and passes read-only fsck exit 0 without repair. The
pre-trial clean data snapshot is then restored with 32 independently hashed
16 MiB write/readback chunks. Its full final hash is again
`93c4dea01614b188171e15528463639023d9fba30c70856dc8926a4808fb6993`.
N45 root/data, both physical GPT copies and M68 root remain byte-identical.
Thus the baseline volumes are preserved after restoration; the guest boot
itself did perform ordinary data writes.

The accepted home-screen boot files are restored to `/profiles/m68ap`.
The stock and camera trial profiles remain separate rollback copies; all
52 N45/home/stock/camera boot files match their manifests. The selector is
back at `D`, the eMMC gadget is read-only, and the phone remains in Jumpdrive
recovery. No Camera app preview or photo capture is accepted.

[Compact physical evidence](../validation/pinephone-camera-gate0-2026-10-01.json)
and [the separate Ghidra interface map](95-m68ap-camera-interface-map.md).
Private full logs, volume copies and rollback ledgers remain under
`work/camera-research-20261001-001/`.
