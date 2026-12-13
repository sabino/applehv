# PinePhone FEL SRAM LED probe

`probe.S` is an original AArch32 routine linked at physical `0x10000`. It uses
only caller-saved registers, makes no calls, uses no stack, and returns with
`bx lr`. It changes only the function nibbles and data bits for PD18 (green),
PD19 (red), and PD20 (blue): blue during a fixed-count delay, then red. The
delay is bounded by `0x00400000` loop iterations; its wall-clock duration
depends on the CPU clock. Red remaining lit does not prove FEL resumed; the
host runner must issue a second version request after execution.

The pins, active-high polarity, and PIO address are from the pinned [PinePhone
device tree](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi)
and [A64 user manual](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf).
PD18/PD20 also have the separate physical boot-probe evidence in
`docs/26-pinephone-boot-probe.md`; PD19 is source-backed, not yet locally
observed by this probe.

Build without accessing a phone or storage device:

```sh
python3 scripts/build_pinephone_fel_probe.py --out work/fel-probe-build-new
```

The builder refuses an existing output directory. Its manifest records exact
source and binary hashes, a `0x10000` load/entry address, and a 4096-byte size
limit. Build success is only a host result. Physical execution requires a
separate reviewed FEL runner with a read-back hash check and a post-return
version command. No clocks, PMIC, DRAM, MMC, UART, or display registers are
accessed by this routine.
