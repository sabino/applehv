# 32. AArch32 physical timer FIQ route

Active issue: AHV-020. Date: 24 September 2026. This original diagnostic verifies that the partial PinePhone QEMU machine can deliver the A53 physical timer as an AArch32 FIQ. It does **not** connect the timer to XNU, boot iPhone OS on the A64, or establish physical PinePhone behavior.

The unchanged 4A102 kernel's observed `_ml_init_timebase` interface includes a platform FIQ handler, a 64-bit timebase callback, and decrementer callbacks. [The earlier callback inspection](30-a53-timebase-boundary.md) explains why the IRQ-only timer probe did not cover that exception route.

The probe uses the same architected physical timer PPI 30 as the IRQ probe. It gives AArch32 FIQ mode its own stack, places `fiq_main` at vector offset `0x1c`, sets `GICC_CTLR` Group 0 enable plus `FIQEn`, unmasks FIQ, and acknowledges ID 30 through `GICC_IAR` and `GICC_EOIR`. [Arm's GICv2 architecture specification](https://documentation-service.arm.com/static/5f8ff196f86e16515cdbf969) specifies Group 0 FIQ signaling when those bits are set. The [QEMU GIC model](https://github.com/qemu/qemu/blob/master/hw/intc/arm_gic.c) implements the corresponding Group 0 `FIQEn` route; our local machine inherits QEMU's GIC and maps its register windows to the A64 addresses.

Run locally with the reviewed PinePhone 1.2 DTB and the existing `qemu-system-aarch64` build:

```sh
python3 scripts/run_pinephone_a32_irq_probe.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/pinephone-a32-fiq-probe-001 --delivery fiq
```

The immutable private run reported `GICC_CTLR=0x00000009`, `CNTFRQ=0x03b9aca0`, increasing 64-bit physical counter values, `FIQ_ID=0x0000001e`, and `A32_TIMER_FIQ_PASS`. The runner checked the complete serial record and stopped the guest. The [compact validation record](../validation/pinephone-qemu-a32-fiq-2026-09-24.json) references `work/pinephone-a32-fiq-probe-001/report.json` for exact commands, source digests and serial output. A new IRQ regression run passed as well, preserving the earlier interrupt route and image digest.

This resolves the **QEMU delivery question**, not the XNU integration question. The next boundary is installing A53 timebase and decrementer callbacks in XNU, programming and acknowledging the GIC without Samsung timer/VIC MMIO, and proving that XNU's FIQ vector reaches its own decrementer path. The diagnostic still uses inherited QEMU `virt` RAM/GIC/timer behavior, and the physical A64 counter frequency remains unmeasured.
