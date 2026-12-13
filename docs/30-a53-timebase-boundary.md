# 30. A53 timebase and the 4A102 kernel boundary

Active issue: AHV-020. Date: 24 September 2026. This is an original AArch32 timer diagnostic in the partial PinePhone QEMU machine and a static inspection of the unchanged 4A102 kernel. It does not integrate the timer with XNU or boot iPhone OS on A64.

## Observed kernel interface

Local disassembly of the private, unchanged 4A102 kernel (`work/iphone-4a102-preparation-001/kernel.raw`, SHA-256 `82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f`) shows `_ml_init_timebase` at `0xc00614c8` storing four function pointers in per-CPU fields `+0x70`, `+0x68`, `+0x6c` and `+0x74`, and timer MMIO and flags in `+0x78` and `+0x7c`. `_ml_get_timebase` at `0xc006155c` dispatches through the `+0x68` pointer, with a 64-bit result in `r0:r1`. The S5L8900 implementation at `0xc0061650` obtains that result from Samsung timer MMIO and per-CPU offsets. The `+0x6c` and `+0x74` slots are used for decrementer reads and writes. The first slot is the platform FIQ handler. These are observed binary interfaces, not recovered source declarations.

The kernel's `_pe_arm_init_interrupts` selects `s5l8900x-io` and sets up Samsung timer/VIC registers before installing that table. Therefore substituting only a timebase reader is insufficient. The A64 GIC interrupt delivery, timer setup, FIQ/decrementer contract and clock declaration all need a native implementation. [Earlier machine-layer trace](22-kernel-entry-contract.md).

## Original A53 diagnostic

The probe now has small independent AArch32 routines for `CNTFRQ`, the 64-bit physical counter `CNTPCT`, and the EL1 physical timer's `CNTP_TVAL` and `CNTP_CTL`. The Cortex-A53 manual identifies these registers in its AArch32 Generic Timer summary and notes that the system counter itself is supplied by the SoC. [Arm Cortex-A53 technical reference manual, chapter 10](https://documentation-service.arm.com/static/6040c321ee937942ba301626).

`scripts/run_pinephone_a32_irq_probe.py` compiled this source and ran it on the local `applehv-pinephone-contract` QEMU A53 machine with the reviewed PinePhone 1.2 DTB. With the AArch32 short-descriptor MMU on, the guest reported a QEMU counter frequency of 62,500,000 Hz, then `TIMEBASE_START=0x00000000:0x00026329`, `TIMEBASE_END=0x00000000:0x00026ed9` and `TIMEBASE_IRQ=0x00000000:0x00163306`, followed by interrupt ID 30 and both pass markers. The runner checked ordered 64-bit values and stopped the guest after its pass marker. The result is preserved in [the compact validation record](../validation/pinephone-qemu-a32-timebase-2026-09-24.json); full build commands and serial output are private in `work/pinephone-a32-irq-probe-006/report.json`.

The live **iPod** iBoot tree declares 6,000,000 Hz for its Samsung timebase; the QEMU A53 architectural counter reports 62,500,000 Hz. These values cannot be interchanged without changing the kernel's clock declaration or adding a mathematically reviewed conversion. The physical PinePhone's counter frequency remains unmeasured. No Apple callback pointer, kernel binary, XNU scheduler, storage driver, display, touch, Wi-Fi or modem was exercised in this run.

## Next acceptance

Implement a native A53 reset and memory-attribute path that replaces both uses of the unsupported ARM1176 PPMR. Then supply a PinePhone Apple-format tree with measured clock values, connect the A53 counter and timer through the observed XNU callback ABI, and deliver timer interrupts through an A64 GIC path compatible with XNU's exception handling. Rerun the unchanged-kernel handoff diagnostic without a private instruction substitution and record the next fault or first actual kernel console output. The iPhone M68AP live handoff remains a separate reference capture.

A later [private console diagnostic](31-pinephone-xnu-console-diagnostic.md) did obtain early kernel text after temporary staged-memory substitutions. It did not meet the unchanged-kernel or native-timer acceptance above.

## Superseding frequency evidence, 27 September 2026

The phone's counter is now measured at 24 MHz, and the current PinePhone
QEMU contract defaults to exact 24 MHz counter/deadline conversion. The
earlier 62.5 MHz results above remain historical. Old private trees can use
`-cpu cortex-a53,cntfrq=62500000`; CPU and tree frequencies must agree.
Guest IRQ and missing-group controls pass at both values. See the
[physical clock test](80-pinephone-clock-and-storage-reliability.md) and
[QEMU update](81-pinephone-qemu-physical-feedback.md).
