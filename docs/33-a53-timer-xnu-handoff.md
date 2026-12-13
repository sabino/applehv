# 33. A53 timer callbacks in the 4A102 XNU diagnostic

Active issue: AHV-020. Date: 24 September 2026. An original A53 timer adapter was exercised against a **private staged-memory diagnostic copy** of the iPod 4A102 kernel in the partial PinePhone QEMU machine. The adapter reached XNU's FIQ/decrementer path and moved boot text from 239 to 10,739 bytes. This is not a native XNU port, a full PinePhone emulator, an iPhone userspace boot, or a test image.

## Original port code

`platform/native/pinephone-xnu-a53-timer` implements the observed 32-bit XNU timebase/decrementer callback ABI. Its initializer accepts XNU's I/O mapper and callback installer as parameters, maps the A64 GIC distributor and CPU interface, enables physical timer PPI 30 as Group 0 FIQ, and installs callbacks for `CNTPCT`, `CNTP_TVAL`, `CNTP_CTL`, and FIQ acknowledgment. The handler disarms the timer before `GICC_EOIR`, updates XNU's per-CPU decrementer shadow, and branches to a separately resolved XNU decrementer entry. The A64 GIC addresses follow the [upstream A64 device tree](https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi); [Arm's GICv2 specification](https://documentation-service.arm.com/static/5f8ff196f86e16515cdbf969) defines the Group 0 FIQ route.

Build the original adapter without Apple input:

```sh
python3 scripts/build_pinephone_xnu_a53_timer.py \
  --out work/pinephone-xnu-a53-timer-build-next
```

The builder produces a relocatable AArch32 object, checks the required adapter symbols and two deliberately unresolved XNU entries (`xnu_decrementer_entry` and `xnu_cpu_signal_handler`), rejects emitted SIMD instructions, hashes its sources and object, and refuses to overwrite an output directory. The soft-float restriction is operationally necessary: a first private run compiled with Cortex-A53 defaults reached the adapter but faulted at a generated `vld1.64` before installing callbacks. The CPU-signal entry was added by the later [SGI integration](34-a53-xnu-deferred-clock-irq.md).

## Measured XNU boundary

The corrected private diagnostic used the same unchanged 4A102 input and earlier private PPMR/UART substitutions. A private, ignored staged-memory copy redirected `_pe_arm_init_interrupts` to the original A53 adapter; its firmware-specific trampoline, linked addresses, and binary patch are **not** tracked or distributed. The adapter called the kernel's I/O mapper for both GIC windows and its original `_ml_init_timebase` to install the new callbacks. The QEMU trace translated the A53 counter and timer callbacks, recorded one actual `Taking exception 6 [FIQ]`, ran the adapter's GIC acknowledgment, and branched into XNU's `_fleh_dec`. The guest then printed 10,739 UART bytes, including the Darwin banner, 74 prelinked modules, and IOKit driver startup. A bounded 22-second rerun produced the same 10,739 bytes and one FIQ.

The trace did **not** translate `_rtclock_intr`. At the observed FIQ, XNU's interrupted state had IRQ masked, so `_fleh_dec` selected its `_cpu_signal` route. Local disassembly shows that `_cpu_signal` sets a pending bit and delegates hardware notification through `_PE_cpu_signal`; the paired signal handler can call `_rtclock_intr`. This identifies a native GIC software-interrupt and IRQ-controller path that remains to be implemented. It does not prove that timer delivery is the only remaining scheduler gate.

The last UART line is in `AppleS5L8900XPowerController::start`. The final trace block repeatedly reads a register after Samsung power-driver writes that QEMU reports as unsupported pflash command sequences. The current diagnostic tree still advertises Samsung power, GPIO, VIC, storage and other devices; those properties cannot define a usable A64 board. A native PinePhone Apple tree and replacement drivers are required. The [compact evidence](../validation/pinephone-qemu-xnu-a53-timer-2026-09-24.json) names the ignored build and run reports, including the failed SIMD run.

## Next acceptance

Connect XNU's deferred timer signal to a native GIC SGI/IRQ path and prove `_rtclock_intr` executes and rearms the timer. Replace the Samsung device descriptions with reviewed A64 nodes as native drivers become available, starting with the blocking power-controller path. Re-run a bounded boot with the original input kernel and record every private substitution separately. No Apple userspace, touchscreen, Wi-Fi, modem, or eMMC operation has been exercised here.

The subsequent [GIC SGI diagnostic](34-a53-xnu-deferred-clock-irq.md) met the deferred `_rtclock_intr` acceptance in QEMU. The native driver and physical-GIC gates remain open.
