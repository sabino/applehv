# 34. XNU deferred clock delivery through an A53 GIC SGI

Active issue: AHV-020. Date: 24 September 2026. A private staged-memory 4A102 diagnostic in the partial PinePhone QEMU machine now enters XNU's `_rtclock_intr` after a physical-timer FIQ is deferred. It remains an iPod kernel diagnostic; there is no iPhone OS userspace boot or physical PinePhone result.

## Why one FIQ did not complete the clock path

The prior [timer handoff](33-a53-timer-xnu-handoff.md) delivered one FIQ while the interrupted XNU state had IRQ masked. The observed `_fleh_dec` path set a per-CPU pending signal through `_cpu_signal`; local disassembly shows `_cpu_signal_handler` can consume that bit and call `_rtclock_intr`. The kernel's existing `_PE_cpu_signal` delegates to an Apple interrupt-controller object, which is not a native A64 GIC implementation.

The original A53 adapter now configures PPI 30 as Group 0 FIQ and SGI 1 as Group 1 IRQ. Its FIQ handler disarms and acknowledges the timer, sends SGI 1 to CPU 0 when the interrupted state had IRQ masked, restores XNU's banked FIQ handler registers, then enters `_fleh_dec`. The adapter installs an IRQ callback in the observed per-CPU handler slot; XNU's own `_fleh_irq` invokes it. That callback acknowledges only SGI 1 and calls XNU's existing `_cpu_signal_handler`. Unknown IDs stop the diagnostic rather than being acknowledged as successes. [Arm's GICv2 specification](https://documentation-service.arm.com/static/5f8ff196f86e16515cdbf969) defines the SGI target list and interrupt groups.

The first bounded SGI run stopped at the unknown-ID guard after a real IRQ. A QEMU monitor register capture showed `R04=0x000003fe`: ID 1022. The [QEMU GIC source](https://github.com/qemu/qemu/blob/master/hw/intc/arm_gic.c) returns 1022 when its secure-style CPU-interface view sees a Group 1 interrupt with `AckCtl` clear. The local `secure=off` QEMU model accepted `GICC_CTLR=0x0f` (both groups, AckCtl and FIQEn). This is a **QEMU-model setting**, not a validated PinePhone firmware/security-state configuration; the physical GIC access policy requires separate measurement.

The corrected eight-second diagnostic (`work/native-xnu-sgi-004/report.json`) used a private patch of a staged-memory copy, leaving the original Apple input and tracked tree free of Apple binary patches. QEMU recorded 1,539 timer FIQ exceptions, seven IRQ exceptions, translation through the adapter's FIQ and IRQ callbacks, XNU's `_cpu_signal_handler`, and actual execution of `_rtclock_intr`. It printed 11,162 UART bytes, including IOKit startup. The trace recorded no Undefined or Data Abort exceptions in that run. The source-tracked adapter builds as a soft-float relocatable object with two intentionally unresolved XNU entry symbols; [compact evidence](../validation/pinephone-qemu-xnu-sgi-2026-09-24.json) identifies the private build, negative register capture and corrected run.

`in_asm` records a translation when code first executes; it does not count each later call to `_rtclock_intr`. The exception counts show repeated hardware timer delivery, while the trace proves at least one clock-interrupt call. The guest still stops at `AppleS5L8900XPowerController::start`: its Samsung register polling produces unsupported pflash command sequences in this QEMU layout. A native A64 board tree and power driver are required before this can be a credible PinePhone OS boot.

## Next acceptance

Replace the Samsung power node with a reviewed A64 power/PMIC boundary in the private diagnostic Apple tree, retaining a truthful failure when no native driver exists. Re-run to identify the next concrete driver gate. Separately validate the GIC group/security-state policy under the PinePhone boot chain before attempting a physical image. No storage, display, touchscreen, Wi-Fi, modem or app behavior was exercised in this diagnostic.

The [follow-up power-node isolation](35-pinephone-xnu-power-and-storage-gate.md) advanced past this stall and exposed the Samsung flash-controller/storage gate. It remains a diagnostic without a native PMIC driver.
