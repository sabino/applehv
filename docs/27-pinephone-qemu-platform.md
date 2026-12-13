# 27. PinePhone QEMU platform contract

Active issue: AHV-020. This chapter tracks the path from the physical PinePhone boot probe to a local A64 platform model. It is not a claim that iPhone OS boots on that platform.

## Two reference machines and one target

| Machine | Current purpose | Kernel/peripherals seen by its guest |
| --- | --- | --- |
| QEMU-iOS `iPod-Touch` | Same-build N45AP 1.1.4 comparison | Real iPod XNU and userspace with modeled S5L8900 devices |
| `applehv-pinephone-contract` | A64 platform entry experiment | Original ARM64 probes on QEMU `virt` foundations, with A64 UART0 transmit, PD18/PD20 LED state and GICv2 register windows |
| Physical PinePhone | Final native target | A64 board firmware and, eventually, adapted XNU and iPhone OS userspace |

The new QEMU machine is deliberately named a **contract**: it inherits QEMU `virt` RAM, GIC, timer and direct `-kernel` handoff, and overlays only selected A64 address windows. QEMU documents that `virt` is a generic virtual platform, not a model of real hardware. [QEMU Arm `virt` documentation](https://www.qemu.org/docs/master/system/arm/virt)

The contract machine requires `-dtb`. It accepts a reviewed PinePhone DTB as the boot input, uses a Cortex-A53, maps UART0 at `0x01c28000` to the second QEMU serial backend, and models the PD configuration/data words at `0x01c20874` and `0x01c2087c`. Read-only `/machine` QOM properties `blue-led` and `green-led` require both GPIO output mode and a high data bit. All other PIO accesses are logged as unsupported. QEMU `virt` reserves the low address range for pflash, so the two A64 MMIO windows explicitly override that range. The UART path is transmit only: receive interrupts, pin mux and clock control are absent. The physical pin and address provenance is in [the boot-probe record](26-pinephone-boot-probe.md).

The exact physical Image that the user tested reached the blue LED marker on the phone. The QEMU contract is intended to run that same original Image and PinePhone FDT, then compare `BOARD=PINEPHONE` serial output and QMP LED state with the physical marker. This does not validate the original Apple BootROM, the S5L8900 kernel, A64 boot ROM/SPL, real display or touchscreen. The local QTest script also checks mode/data semantics using an original synthetic FDT and no CPU execution.

## Local build and checks

The external QEMU source remains under `vendor/qemu-ios` and its tracked patch series under `integrations/qemu-ios/patches`. Its original ARM binary remains the N45AP baseline. The AArch64 build uses a separate ignored directory. On this host, the older QEMU source needed optional io_uring, libnfs and eBPF backends disabled because their current host APIs no longer match it; `-lcrypto` links the inherited iPod device model. No host package was installed.

```sh
mkdir -p vendor/qemu-ios/build-applehv-aarch64
cd vendor/qemu-ios/build-applehv-aarch64
../configure --target-list=aarch64-softmmu --disable-docs --disable-werror \
  --disable-slirp --disable-linux-io-uring --disable-libnfs --disable-bpf \
  --with-git-submodules=ignore --extra-ldflags=-lcrypto
ninja qemu-system-aarch64
cd ../../..
python3 scripts/check_qemu_pinephone_contract.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64
```

The bounded CPU test uses `work/pinephone-arm64-probe-003/Image` and the PinePhone 1.2 DTB backed up from the reviewed JumpDrive FAT volume; those private inputs remain outside git. The QEMU launch supplies a null first serial backend and a file-backed second backend, because the parent `virt` PL011 uses serial backend zero and modeled A64 UART0 uses backend one. The shared Image uses the documented ARM64 direct-kernel protocol: QEMU passes the DTB address in `x0`. [QEMU `virt` documentation](https://www.qemu.org/docs/master/system/arm/virt)

```sh
python3 scripts/run_qemu_pinephone_contract.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --image work/pinephone-arm64-probe-003/Image \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/pinephone-qemu-contract-next
```

The run uses separate QEMU serial backends but writes the A64 UART stream to the selected evidence directory. A short `/tmp` QMP socket avoids the host's Unix socket pathname limit on the long project path. It refuses an existing output directory.

## Observed first result

The rebuilt QEMU binary (`SHA-256 57ec5583a748319100084f5dc6ef3c17cdecca01b7d0514b92b943447402e275`) passed six original QTest observations: reset, data without output mode, blue output, both outputs, blue input and system reset. With the same Image that lit the phone's blue LED (`SHA-256 6f2866d64b442cf21331d27c54c8316a8d82156c2dbd6bf25717f81980969f92`) and the reviewed PinePhone 1.2 DTB, a bounded CPU run printed `BOARD=PINEPHONE`, `CURRENT_EL=0x8`, Cortex-A53 `MIDR=0x410fd034` and `BOOT_PROBE_PASS`; QMP reported blue on and green off. QEMU exited normally after the runner's `quit`. The run made no unsupported-PIO warnings. The QEMU source is local commit `71d9a9986d31e0b52489dd7e095f27669e05a63c`, preserved as patch 17. [Tracked validation record](../validation/pinephone-qemu-contract-2026-09-24.json).

The original QEMU-iOS ARM build still succeeded. Its synthetic iPod multitouch, MBX 2D and MBX 3D suites passed 13, 55 and 32 observations after this machine was added. These checks do not exercise an iPod UI session. The physical phone has confirmed only the blue LED marker; its UART output and EL remain unobserved.

## GIC and timer slice

The PinePhone 1.2 DTB and the upstream Allwinner A64 device tree place a GIC-400 distributor at `0x01c81000` and CPU interface at `0x01c82000`; the architected physical timer is PPI 14 (interrupt ID 30). [Linux A64 device tree](https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi). The contract machine now exposes QEMU's existing GICv2 distributor and CPU interface at those two addresses, with overlapping low-memory mappings above its inherited pflash region. It requires GICv2 and rejects an explicit GICv3 selection. The GIC-400 hypervisor and virtual CPU interface windows at `0x01c84000` and `0x01c86000` are **not** modeled. This is register-window compatibility for an early diagnostic, not a full GIC-400 or PinePhone implementation.

The original `platform/baremetal/pinephone-irq-probe` Image enters AArch64 EL1 from the QEMU direct-kernel EL2 handoff, sets its exception vectors, enables the GIC distributor/CPU interface and physical timer PPI through the A64 addresses, and waits for an IRQ on the UART. It does not use Apple code. Build and run it with the reviewed PinePhone DTB:

```sh
python3 scripts/run_pinephone_irq_probe.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/pinephone-irq-probe-next
```

The output directory must be new. The runner records source, DTB, QEMU and Image hashes, compile/launch commands and UART output. It bounds the run, terminates QEMU after a pass marker and reports that termination as runner initiated. In the observed run, the guest printed `EL=0x4`, nonzero `GICD_TYPER`, `IRQ_ID=0x1e` and `EL1_TIMER_IRQ_PASS`. `CNTFRQ` was 62.5 MHz in this **QEMU** run; the physical PinePhone counter frequency has not been measured. Nine QTest observations passed, including distributor/CPU-interface alias access and rejection of GICv3, and the prior blue-LED CPU probe passed again. QEMU source commit `c5a239f8b46d2682f18abe8895ff39f864b60c48` is preserved as patch 18. [Tracked IRQ validation record](../validation/pinephone-qemu-irq-2026-09-24.json).

The EL1 result is AArch64. The separate 32-bit diagnostic below tests the execution state required by the iPhone OS 1.1.4 kernel. The physical phone's blue LED observation does not validate either interrupt path.

## AArch32 timer interrupt

`platform/baremetal/pinephone-a32-irq-probe` contains an original ARM64 Image wrapper and an AArch32 payload. The wrapper enters AArch32 SVC from EL2 with stage 2 disabled. The 32-bit code installs its own exception vectors and IRQ stack, programs the GIC through the two A64 windows, arms the architected physical timer with AArch32 CP15 operations, and reports the interrupt through A64 UART0. The build concatenates the separately linked AArch32 payload into the Image at physical `0x40200000`. The first bounded run left the guest MMU off; its immutable evidence is retained in the AArch32 IRQ record below.

```sh
python3 scripts/run_pinephone_a32_irq_probe.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/pinephone-a32-irq-next
```

The bounded run printed `CPSR=0x000001d3` (SVC, interrupts initially masked), `GICD_TYPER=0x8`, `IRQ_ID=0x1e` and `A32_TIMER_IRQ_PASS`. The Image header validated; the runner recorded source/input/binary hashes and stopped QEMU after the pass marker. This demonstrates a 32-bit privileged timer/IRQ route on QEMU's A53 model with the selected A64 MMIO addresses. It does **not** exercise the real XNU kernel, its MMU/cache setup or the physical PinePhone. [Tracked AArch32 IRQ evidence](../validation/pinephone-qemu-a32-irq-2026-09-24.json).

The follow-up diagnostic enables an AArch32 short-descriptor stage-1 MMU. It identity-maps the 128 MiB QEMU RAM as uncached Normal memory and maps virtual `0xf1c00000` to the physical `0x01c00000` A64 MMIO section as Device memory, using a section descriptor with privileged access and execute-never. After enabling the MMU, its UART and GIC accesses use the translated addresses. The run printed `MMU_SCTLR=0x00c50839` (M set; C and I clear), descriptor `0x01c10416`, GIC type `0x8` and the same timer IRQ pass. That demonstrates the selected translated Device access plus interrupt path in QEMU; it does not establish the XNU kernel's page tables, cache/coherency behavior or PPMR replacement. [AArch32 MMU evidence](../validation/pinephone-qemu-a32-mmu-2026-09-24.json). The descriptor format follows the same reviewed AArch32 definitions used by the earlier [CPU mapping experiment](23-aarch32-cpu-tests.md).

Real A64 ROM/SPL, clocks, storage, PMIC, display, touch, Wi-Fi and modem remain unmodeled. The next OS-level task is to reconstruct the XNU 933 entry and machine-layer boundary from the 4A102 kernel, then provide native A53 MMU/cache and A64 interrupt/timer setup without relying on its S5L8900 PPMR accesses. iPod N45AP and iPhone M68AP remain separate S5L8900 reference profiles. No native OS or eMMC image is ready.

The subsequent [measured handoff experiment](28-pinephone-xnu-entry.md) now enters the unchanged 4A102 kernel and reaches `_arm_init` on this partial machine. The first observed frontier is the unsupported ARM1176 PPMR access; the kernel still does not boot here.

The AArch32 probe now also reads the A53 architectural 64-bit physical counter through a separate routine and verifies that it increases before and after the physical timer interrupt. It passed in the partial QEMU machine with the MMU on; the measured QEMU frequency is 62.5 MHz, not the live iPod tree's 6 MHz timebase. This identifies a usable CPU-side timer mechanism and the remaining XNU callback/frequency boundary. It is not integrated into the Apple kernel. [Timebase analysis and evidence](30-a53-timebase-boundary.md).

A [private XNU console diagnostic](31-pinephone-xnu-console-diagnostic.md) mapped A64 UART0 into the legacy kernel's virtual I/O area and printed the real early 4A102 kernel banner through this QEMU model. It required private staged-memory substitutions for the unsupported PPMR read and Samsung UART routine; it did not make the kernel boot natively or model the rest of the PinePhone.

The [MMC0 follow-up](36-pinephone-qemu-microsd-contract.md) exposes the existing QEMU Allwinner SD host model at the board's removable microSD controller address and tests a synthetic card CMD0 and SPI 60. The ARM64 boot probe and AArch32 timer probe still pass. MMC1, MMC2 and an XNU storage adapter remain absent.

## Why the Apple OS does not boot here yet

The N45AP firmware runs on an S5L8900 machine. This new machine supplies an A53 and a tiny fraction of the A64 peripheral map. Passing its iBoot, kernel or DTB to this machine would not turn Samsung MMIO accesses into Allwinner accesses. For the user's native target, the next OS milestone is an XNU entry and machine-layer adaptation for the A64, followed by storage, graphics and input interfaces that the original userspace actually needs. The iPod QEMU implementation remains the behavioral comparison while that adaptation is developed. M68AP iPhone firmware is a separate same-SoC reference profile, not a PinePhone firmware choice.

An eMMC image becomes a valid deliverable only after a removable test image can boot and use the real board's display, touch and writable storage through that adapted kernel. Wi-Fi, modem and app coverage need separate end-to-end checks. No eMMC write is part of this issue.

## Later local scanout and input contract

The local QEMU source now has an opt-in `framebuffer-pinephone=on` property
alongside `framebuffer=on`. It scans 720 × 1440 XRGB8888 pixels from RAM at
`0x47c00000`, matching the physical handoff reservation. The earlier
320 × 480 RAM scanout remains the default for comparison. A QTest writes a
pixel at the physical address, reads it back and checks the QMP screenshot
dimensions. This is a host view of guest RAM; it does not emulate the A64
display engine, DSI, panel power or touch controller. The physical NuttX
display initializer has not completed in this partial machine. An isolated
FEL-style launch at the corrected `0x40080000` entry on patch 27 stopped before
`fb_register()`; its guest-error trace reached an unsupported UART0 register
at `0x01c2807c`, then an exception loop. That run could not establish a later
display failure or success.

The same source patch exposes a QEMU-only diagnostic input bridge at
`0x0b000000` for button bits and a change counter. It is outside the A64
peripheral map and is not a PinePhone hardware interface. QTest checks its
press/release and QMP control behavior. The associated XNU input service is
still experimental; no physical touch or button path is demonstrated.
The source is pinned as patch 26 in the
[integration lock](../integrations/sources.json).

## Display PLL register increment

Patch 27 models the A64 CCU `PLL_DE_CTRL_REG` at `0x01c20048`. Its reset value
is `0x03006207`; bit 28 is read-only `LOCK`. For an enabled, valid integer or
fractional setting, the model reports lock after one millisecond of QEMU
virtual time. That settling interval is a deterministic approximation, not a
measured physical lock time. The physical LCD initializer programs
`0x81001701` and waits for `LOCK`; the [A64 User Manual, section 3.3.5.12](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
defines those fields. The QEMU machine also maps its existing PIO, CCU and
UART0 windows into the secure CPU view; otherwise inherited `virt` pflash
shadows them before the guest leaves EL3.

An original AArch64 register probe tests the CCU in both secure and
nonsecure views. It reads `0x03006207` after reset, `0x81001701` immediately
after programming, and `0x91001701` after the bounded poll. A write that
tries to set read-only `LOCK` while disabling the PLL reads back
`0x01001701`; an invalid integer divisor remains unlocked at `0x8100000f`.
Run `scripts/check_qemu_pinephone_de_pll.py` with the built QEMU binary, a
reviewed PinePhone DTB, and a new output directory. The focused test executes
both views when those local inputs are present. This confirms the CCU slice
only. TCON, DSI, panel/PMIC behavior, display-engine DMA and a completed
`fb_register()` remain unverified. The patch-27 full NuttX run stopped earlier
at UART0 `+0x7c` as described above. [Measured PLL probe record](../validation/pinephone-qemu-de-pll-2026-09-25.json).

## UART0 status increment

Patch 28 adds the A64 `UART_USR` read-only status register at UART0 `+0x7c`.
The [A64 User Manual, section 7.3.5.13](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
specifies reset value `0x6`: transmit FIFO empty, transmit FIFO not full,
and `BUSY=0`. This partial machine's inherited 16550-compatible UART sends
through its host character backend synchronously, so the status extension
reports that idle transmit state; unsupported writes are logged. A guest
probe reads `0x6` before and after an attempted write to the read-only
register, transmits `U`, confirms the host serial byte, and reads `0x6`
again. It passes in secure and nonsecure CPU views. RX FIFO/interrupt timing
is not modeled by this extension.

The exact-entry NuttX diagnostic now prints through UART0 and reaches its
`AppBringUp` task and `up_fbinitialize()`. It takes a synchronous external
abort at physical `0x01f01428` (`ELR=0x400b95dc`) while reading the R_PRCM
APB0 gate before backlight setup. Disassembly of the exact raw Image shows
`ldr w1, [x10]` at that PC, with `x10=0x01f01428` and the next stage marker
54. QEMU reports the address as unmapped. The follow-up needs a reviewed
R_PRCM model; the UART increment does not justify
publishing a panel or treating `fb_register()` as successful.
[Measured UART probe record](../validation/pinephone-qemu-uart-usr-2026-09-25.json).

## R_PRCM APB0 increment

Patch 29 maps the R_PRCM register block at `0x01f01400` in both CPU security
views. It stores the APB0 clock gate at offset `0x28` and software reset at
offset `0xb0` as separate read/write registers, resetting both to zero. The
[pinned U-Boot PRCM definition](https://github.com/u-boot/u-boot/blob/b46dd116ce03e235f2a7d4843c6278e1da44b5e1/arch/arm/include/asm/arch-sunxi/prcm_sun6i.h)
and [APB0 enable routine](https://github.com/u-boot/u-boot/blob/b46dd116ce03e235f2a7d4843c6278e1da44b5e1/arch/arm/mach-sunxi/prcm.c)
establish those offsets and the PIO bit 0 and RSB bit 3 operations. The
model records gate/reset state; it does not make unimplemented R_PIO or RSB
hardware operate just because their bits are set.

The positive guest probe checks reset zero, independent gate/reset writes,
and clearing each register. A separate negative probe reads unsupported
offset `+0x2c`: QEMU returns a bus transaction error, the CPU traps to its
exception vector, and a marker after the read is never written. Both probes
pass in secure and nonsecure views. In the full NuttX run, the previous R_PRCM abort
clears and the next abort is an unmapped R_PIO read at `0x01f02c04`,
`ELR=0x400b961c`. Disassembly of the exact raw Image shows that PC reads the
PL8–15 pin-mux register just before boot-trace stage 56, during backlight
setup. There is still no panel output or completed `fb_register()`.
[Measured R_PRCM probe record](../validation/pinephone-qemu-prcm-2026-09-25.json).

## R_PIO Port L increment

Patch 30 maps the R_PIO block at `0x01f02c00` in both security views. It
implements the documented PL configure registers 0 and 1, data, drive 0,
and pull 0, with their [A64 User Manual section 3.22](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
reset values and valid pin-field masks. Writes to those registers take effect
only after R_PRCM APB0 PIO gate and reset bit 0 are both set. This matches
the observed physical direct-FEL case in which the PL10 mux write was ignored
until that clock/reset setup. Unimplemented R_PIO offsets return a bus
transaction error.

Guest probes in both security views verify PL8–15 reset `0x00077777`, an
ignored PL10 PWM mux write while gated, accepted PWM mux `0x00077277` after
gate/reset setup, pull/data readback, and an external abort on unsupported
offset `+0x08`. Full NuttX now passes those PL register accesses and stops
next at unmapped R_PWM control `0x01f03800`, `ELR=0x400bccf4`, still inside
backlight setup. The QEMU host scanout still does not emulate the physical
panel, and `fb_register()` has not completed.
[Measured R_PIO probe record](../validation/pinephone-qemu-r-pio-2026-09-25.json).

## R_PWM backlight register increment

Patch 31 maps R_PWM at `0x01f03800` in both CPU security views and retains
channel-zero control (`+0`) and period (`+4`) state. The A64 User Manual
lists the R_PWM address but does not document that block's registers. The
board's [pinned NuttX LCD initializer](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/boards/arm64/a64/pinephone/src/pinephone_lcd.c)
explicitly uses the layout of the manual's main PWM channel as an assumption.
The model therefore implements the two words exercised by that initializer:
control bits 9:0 are writable, `READY` bit 28 is read-only zero, and the
period word is retained. Unsupported offsets return a bus transaction error.
The reset period value of zero is a deterministic model choice because the
physical reset value is unspecified. This does not generate PWM or change
panel brightness.

Focused guest probes in secure and nonsecure views verify reset reads,
`0x5f` control and `0x04af0437` period readback, read-only `READY`, and
external aborts for unsupported reads and writes at `+0x8`. The unchanged
NuttX initializer now passes R_PWM setup and next aborts on a write to
unmapped TCON0 `0x01c0c000` at `ELR=0x400bb08c`. The UART shows a synchronous
external abort before `fb_register()` can complete; there is no guest panel
output.
[Measured R_PWM probe record](../validation/pinephone-qemu-r-pwm-2026-09-25.json).

## TCON0 register increment

Patch 32 models the documented TCON0 control, interrupt,
clock, timing, CPU-interface, trigger and safe-period words exercised by the
pinned NuttX LCD initializer. It masks reserved and read-only bits, keeps
interrupt status clear because there is no timing backend, and returns a bus
error for unsupported offsets. This is register state, not a TCON pixel stream.
The [A64 User Manual, section 6.2](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
documents the register fields.

The pinned [U-Boot LCDC layout](https://github.com/u-boot/u-boot/blob/127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3/arch/arm/include/asm/arch-sunxi/lcdc.h)
and [NuttX initializer](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/arch/arm64/src/a64/a64_tcon0.c)
both place the TCON1 tristate word at TCON0 `+0xf4`, although the A64 manual
lists it under a separate TCON1 base. The model accepts the observed
all-ones write there. NuttX writes `8` to `+0xf8`, which it labels an
undocumented ECC FIFO word; the model accepts only that observed write
and faults other writes and reads. These two cases remain provisional.

The secure and nonsecure guest probes pass positive register checks and
unsupported FIFO read/write faults. The unchanged NuttX Image now reaches
the RSB controller at `0x01f03400` and aborts on its first write,
`ELR=0x400bb6ac`. It still has no PMIC/RSB model or completed
`fb_register()`. The source is pinned as patch 32 in the integration lock.
[Measured TCON0 record](../validation/pinephone-qemu-tcon0-2026-09-25.json).

## RSB identity increment

Patch 33 adds the A64 RSB window at `0x01f03400` to both secure and
nonsecure memory views. It implements the register and command sequence
exercised by the pinned NuttX initializer: APB0 clock/reset and PL0/PL1 mux
requirements, soft reset, clock divisor, device mode, status clear, runtime
address assignment (`0x3a3` to `0x2d`), and an AXP803 chip ID read of `0x51`.
Unsupported register offsets return a bus error. The first AXP803 regulator
write, register `0x15` value `0x1a`, returns an RSB transaction error; no
voltage rail or PMIC side effect is claimed. The A64 manual identifies the
[RSB address window](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf);
the pinned [U-Boot RSB definitions](https://github.com/u-boot/u-boot/blob/127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3/arch/arm/include/asm/arch-sunxi/rsb.h)
and [NuttX transaction sequence](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/arch/arm64/src/a64/a64_rsb.c)
support the exercised register behavior. The ID value was also observed on
the physical AXP803 in the earlier retained diagnostic.

Secure and nonsecure probes each passed the positive initialization/ID/error
sequence and three negative abort cases. The unchanged NuttX LCD Image now
reports `fb_register() failed: -1` after the unsupported regulator request,
without a data abort. This is the next measured frontier; the QEMU model
does not yet power or render a panel. The source is pinned as patch 33.
[Measured RSB record](../validation/pinephone-qemu-rsb-2026-09-25.json).

## AXP803 register increment

Patch 34 adds the [AXP803 v1.0 datasheet](https://linux-sunxi.org/images/f/f4/AXP803_Datasheet_V1.0.pdf)
reset values and the six RSB transactions used by the pinned
[NuttX PMIC initializer](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/boards/arm64/a64/pinephone/src/pinephone_pmic.c):
DLDO1 voltage `0x15=0x1a`, its enable bit in `0x12`, GPIO0 LDO voltage
`0x91=0x1a`, GPIO0 low-noise LDO mode `0x90=0x03`, DLDO2 voltage
`0x16=0x0b`, then its enable bit in `0x12`. These values represent 3.3 V,
3.3 V and 1.8 V settings respectively. RD8 returns the stored bytes;
unsupported PMIC registers and an invalid DLDO1 voltage return RSB
transaction errors without changing register state. The model does not
couple the PMIC register bits to voltage, DSI, or a panel.

Secure and nonsecure guest probes passed the complete sequence, reset-value
and changed-value readback, and transaction-error controls. The unchanged
NuttX Image now passes PMIC setup but aborts on the next unmapped hardware
access: DSI `0x01ca0000`, `ELR=0x400bbbd4`. `fb_register()` has not
completed, and there is no panel output. The source is pinned as patch 34.
[Measured AXP803 record](../validation/pinephone-qemu-axp803-2026-09-25.json).

## DSI register increment

Patch 35 maps the A64 DSI window at `0x01ca0000` into the secure and
nonsecure views. The model requires the documented CCU gate and reset bits,
stores the configuration, timing, packet-header and command-buffer words
written by the pinned NuttX initializer, and masks defined fields. Other
offsets, reserved-bit writes and accesses while gated return bus errors.
The [A64 manual](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
specifies the address and gate/reset bits; the pinned
[Linux sun6i DSI driver](https://kernel.googlesource.com/pub/scm/linux/kernel/git/stable/linux-stable.git/+/5712c3ed549e0dddee096bce24df41db15cb80b5/drivers/gpu/drm/sun4i/sun6i_mipi_dsi.c)
and [NuttX initializer](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/arch/arm64/src/a64/a64_mipi_dsi.c)
identify the exercised register layout. Values whose bit behavior remains
undocumented are limited to the observed setup writes.

The model does not execute DSI instructions or send packets. The instruction
start bit remains set until guest software clears it, and command status
flags do not indicate a transfer. Secure and nonsecure probes passed
configuration readback and unknown-offset, reserved-bit and gated-access
faults. The unchanged NuttX Image now passes DSI configuration and aborts
at the next unmapped block, DSI-PHY `0x01ca1004` (`ELR=0x400bc4f4`).
`fb_register()` has not completed and no panel output is observed. The
source is pinned as patch 35.
[Measured DSI record](../validation/pinephone-qemu-dsi-2026-09-25.json).

## DSI-PHY register increment

Patch 36 maps DSI-PHY at `0x01ca1000` in both security views. It adds the
[A64 MIPI_DSI clock word](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
at CCU `+0x168` and requires that clock plus the existing DSI module
gate/reset. The A64 manual gives the PHY address and clock fields but no
register-level analog behavior. The pinned
[Linux D-PHY driver](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/phy/allwinner/phy-sun6i-mipi-dphy.c)
defines the TX timing, lane-control and analog-setup bit positions used by
the pinned [NuttX setup](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/arch/arm64/src/a64/a64_mipi_dphy.c).
QEMU stores only those exercised words and rejects gated accesses,
unsupported offsets and reserved-bit writes. This is register readback; it
does not create analog lane power or a DSI packet response.

Secure and nonsecure probes each passed the setup readback and four negative
controls. The unchanged NuttX Image now gets past PHY setup without a data
abort, queues a DSI packet (`TX0=0x2c000439`, command size word `9`), and
reports `fb_register() failed: -1`. The guest has cleared its instruction
start bit by the snapshot. Its pinned transmit routine times out when the
bit does not clear autonomously, so command completion is the next likely
frontier; a panel response is not modeled or observed. The source is pinned
as patch 36.
[Measured DSI-PHY record](../validation/pinephone-qemu-dphy-2026-09-25.json).

## Unmapped A64 physical hole

Patch 37 overlays `0x02000000..0x03ffffff` in the PinePhone contract
machine with a region that logs the physical address, access size and CPU
security attribute, then returns `MEMTX_ERROR` for reads and writes. The
[A64 physical memory map](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
has no target in this range. Inherited QEMU `virt` pflash0 otherwise accepts
accesses there, including legacy iPod VIC/EdgeIC addresses `0x02a00000`
and `0x02a02000`. The overlay also covers the secure CPU view, where pflash0
is mapped separately. Pflash outside the hole and the modeled A64 MMIO
windows remain accessible. This is limited to `applehv-pinephone-contract`;
the iPod reference machine is unchanged.

Original AArch64 guest probes passed in both CPU security views: reads at
both hole boundaries and writes to the legacy VIC and EdgeIC addresses
raised synchronous aborts, while reads from pflash on either side and the
A64 GIC distributor completed. This identifies an invalid legacy physical
access rather than providing a compatible EdgeIC controller. It does not
advance the NuttX panel model or make an XNU interrupt provider functional.
[Measured unmapped-hole record](../validation/pinephone-qemu-unmapped-hole-2026-09-25.json).

## Bounded DSI command transmission

Patch 40 adds a digital transmit event for the exercised LP11 -> LPDT -> END
instruction chain. The [A31 register manual](https://lupyuen.github.io/images/A31_User_Manual_v1.3_20150510.pdf)
defines instruction start, TX pending/flag state and the command FIFO.
The pinned [NuttX driver](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/arch/arm64/src/a64/a64_mipi_dsi.c)
and [Linux driver](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/sun4i/sun6i_mipi_dsi.c)
identify the programmed jump chain and completion observation. The model
accepts only bounded, valid DCS short or long packets after checking ECC,
CRC, byte count, DSI gate/reset and configured DPHY state. It schedules TX
completion in virtual time and exposes the pending-to-complete status change.
The scheduling delay is an emulator policy, not a measured A64 transmission
time. No panel response, analog lane waveform or pixel output is modeled.

Secure and nonsecure guest probes passed 18 control and negative cases. The
unchanged NuttX LCD initializer now returns status 0 from panel command
initialization, then stops on the next unmodeled DE setup write to
`SRAM_CTRL_REG1` at PA `0x01c00004`. This is progress through the guest's
transmit wait, not evidence of a lit virtual panel. If the DSI clock or reset
changes during a pending packet, the model withholds completion and leaves
`INSTRU_EN` set until software clears it; hardware recovery from that state
is not modeled. [Measured DSI TX record](../validation/pinephone-qemu-dsi-tx-2026-09-25.json).

## SRAM C ownership for DE2

Patch 42 models only the A64 SRAM C owner selector at System Control
`0x01c00004`: bit 24 selects CPU ownership when set and DE2 ownership when
clear. The [Linux A64 SRAM driver](https://github.com/torvalds/linux/blob/v6.12/drivers/soc/sunxi/sunxi_sram.c)
defines this bit and the [U-Boot DE2 driver](https://github.com/u-boot/u-boot/blob/v2020.07/drivers/video/sunxi/sunxi_de2.c)
clears it before enabling DE clocks. The A64 manual locates the System Control
block but omits this register and its reset word. The model starts CPU-owned
as an explicit emulator policy, accepts only the two values of this bit,
returns `MEMTX_ERROR` for other offsets, access sizes and unsupported bits,
and exposes the same state in secure and nonsecure views. It does not emulate
SRAM remapping or DE DMA. The pinned NuttX comment citing A31 bit 31 is not
treated as an A64 register definition.

Twelve positive and negative guest cases passed. The unchanged NuttX Image
gets beyond its `SRAM_CTRL_REG1` write, then first aborts on a read of DE
`SCLK_GATE` at `0x01000000` (`ELR=0x400bc758`). Earlier unsupported CCU
gate/reset reads and writes are logged; the DE clock path and pixel scanout
are not validated. [Measured SRAM C record](../validation/pinephone-qemu-sram-c-2026-09-25.json).
