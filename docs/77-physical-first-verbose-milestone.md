# 77. Continuing physical XNU boot

Historical experiment record. Later physical results supersede statements
about absent interaction or clean reboot; see [clean reboot](83-pinephone-uart-clean-reboot.md) and [touch](85-pinephone-touch-gate0.md)
and [current status](51-project-status.md). Per-run limits below still apply
to those experiments.

This chapter records the earlier UART and fault-painter frontier. A later
physical MMC2 run selected `BSD root: disk0s1`; its current stopping point is
recorded in [the MMC2 contract](76-pinephone-mmc2-emmc.md).

## Near-term goal

Reach a recoverable physical XNU boot beyond the first original Darwin
verbose line, identify the next nonrecovering fault with an external trace,
and keep the original fault handler active while observing it. The exit test
is physical evidence of root-volume mount or a precisely located stop after
console startup. This is a step toward native iPhone OS; it does not claim
SpringBoard, touch or a working phone image. Existing QEMU results remain
historical comparison evidence; the current test route is the real phone.

## What the phone has shown

The corrected camera decoder reads the early exception's
`LR_und=0xc00611dc`, `SPSR=0x800001d3`: an ARM-state fault at
`c00611d8`. The instruction there is `mcr p15,0,r3,c7,c10,4`, a legacy
CP15 data barrier. The earlier Thumb/HFS interpretation came from a linear
camera projection and is superseded. The dynamic physical fault-word capture
agrees on `0xee073f9a`. The [Cortex-A53 TRM](https://documentation-service.arm.com/static/5e9075f9c8052b1608761519)
defines `SCTLR_EL1.CP15BEN`: clearing bit 5 makes these encodings
undefined. The original VM setup clears it on the A53. A one-bit hook after
`arm_vm_init` restores it; QEMU measured SCTLR changing from
`0x30d0380d` to `0x30d0382d`. A physical run then showed original XNU
Darwin verbose text on the panel.

The QEMU receipt confirms that the first line contains exactly 111 bytes and
has FNV-1a 32-bit hash `0x4c29150f`. On the phone, saturated sideways camera
images show the line shape and progress bars, but do not establish every
character. A temporary callback previously stopped on newline. The
continuing candidate now returns from that callback and replaces a later
deliberate heap-hook park with a tail call to the original allocator.

## Current continuing test

The current candidate's eMMC `kernel.bin`, `console.bin` and
`native.guarded.scr` were read back against their staged SHA-256 values.
The U-Boot script remains 2,470 bytes, as required by the SD selector, but
has no watchdog register writes. The selector consumed the one-shot native
marker and reset itself to `D`, which selects Jumpdrive on the next normal
SD boot. The eMMC and SD host partitions were unmounted before launch.

The matching direct-handoff QEMU smoke run records the complete first-line
receipt and advances beyond the heap hook. It then logs a data abort with
`DFAR=0x40000054`. In the physical run, USB Jumpdrive stayed absent through all
90 seconds sampled. The camera showed the same static verbose text and
diagnostic bands until the user manually rebooted the phone. A charging icon
in the final camera frame followed that reboot; it is not XNU output. No
physical root mount, launchd or SpringBoard is demonstrated.

## Later physical AFE/IRQ and fault-painter runs

### Physical UART capture, 26 September

An Omega2+ UART1 receiver on the PinePhone headphone-jack UART captured the
unchanged stage034 AFE/IRQ eMMC bundle after the microSD one-shot selector
consumed `N` and reset itself to `D`. The [normalized 72-line physical serial
trace](../validation/pinephone-native-serial-2026-09-26.txt) includes U-Boot's
`Entering XNU`, the original kernel's `Starting kernel ...`, and subsequent
S5L8900X driver startup messages. The last received line is
`ApplePCF50635PMU::start: pmu _pmuIICNub: 0xc0c07c80`; no further bytes
arrived over more than two minutes. That identifies the last visible print,
not necessarily the failing operation. It proves physical XNU progressed well
beyond the first verbose line, while root mount and userspace remain unproven.
The private raw 3,246-byte capture is in
`work/native-xnu-serial-physical-20260926-001/uart0.raw` with SHA-256
`9b6a9c031bb3cbe1513d393ee7afa797869520ac3a6a64a38525c7eaa16cdd36`.

On 25 September, the AFE-only helper and then the combined AFE plus
PPI30/SGI1 callback were staged on eMMC and booted through the same
microSD one-shot selector and no-watchdog script. In both runs the phone
showed original iBoot/XNU text and diagnostic bands but no verified later
line. The user read the RTC seconds as 38396 in the first run and 38705 in
the second, proving separate boots. The physical timer and SGI counts were
not captured; QEMU's 51 timer returns do not prove the phone took that path.

A third run kept those helpers and redirected only synchronous exception
vectors to a terminal screen painter. The original text was visible at
camera frame 026; by frame 028 a spatial marker appeared and remained
through the 151-frame capture. Its band position is the painter's **Data
Abort** row. The IRQ vector and combined callback binding were unchanged.
The narrow old register barcode cannot establish an exact PC, DFAR or DFSR.
On a later physical boot, a calibrated spatial readout painted three Data
Abort bands and separate PC, DFAR, DFSR and fixed-sync lanes. A projective
decoder accepted the same `PC=0xc0142816`, `DFAR=0xef6b2000` and `DFSR=7`
from a lossless camera capture and five JPEG frames. Every bit exceeded the
15-point contrast threshold and the sync word matched exactly. The PC is a
Thumb `ldrb` in `IOBufferMemoryDescriptor::initWithPhysicalMask`, touching a
page of an allocated buffer. Under the
[Armv7 short-descriptor fault table](https://documentation-service.arm.com/static/5f8daeb7f86e16515cdb8c4e),
`DFSR=7` is a second-level translation fault. The
diagnostic **stops at the first Data Abort**; prior traces show this same
instruction recovering from page faults, so this image does not identify
the cause of the continuing physical boot stall. The user rebooted and
Jumpdrive USB and the eMMC export returned. The next physical diagnostic
must retain the original abort handler and show whether it recovers.
[The projective photo decoder](../scripts/decode_pinephone_fault_photo.py)
is tracked separately from the private camera captures; its synthetic
perspective and ambiguous-cell tests pass, and its CLI reproduces all six
physical decodes.
[Physical fault evidence](../validation/pinephone-native-physical-fault-2026-09-25.json)
pins the decode, frames, hashes and limits. No physical root mount or
userspace boot is established.

## DRAM map and the QEMU commpage fault

The [A64 memory map](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
places physical DRAM at `0x40000000..0xffffffff`. The board's returning SPL
reported 3072 MiB; a restored 4 KiB page at physical `0x43000000` passed a
pattern test. That test did not exercise all RAM. The partial QEMU machine
backs `0x40000000..0x60000000` (512 MiB). Our staged kernel begins at
physical `0x50000000`; the kernel's advertised allocator range ends at
`0x57400000`. That 116 MiB arena is the memory currently advertised to this
legacy XNU handoff, not the PinePhone's total installed RAM. Its page-table
and commpage backing addresses are inside both
the QEMU backing and the phone's reported DRAM.

| Physical reservation | Half-open range | Position within QEMU's 512 MiB |
| --- | --- | --- |
| QEMU runtime FDT window | `0x40000000..0x40080000` | First 512 KiB; observed FDT is about 90 KiB |
| Initializer image/heap | `0x40080000..0x43000000` | Remainder of first 48 MiB |
| A32 handoff code, stack, display descriptor | `0x43000000..0x43010000`, `0x430f0000..0x43100000`, `0x43200000..0x43201000` | Separate fixed reservations |
| LCD scanout | `0x47c00000..0x47ff5000` | About 124 MiB from DRAM base |
| QEMU FDT guard | `0x48000000..0x48010000` | Separate from scanout |
| Reviewed U-Boot proper image window | `0x4a000000..0x4a100000` | 160–161 MiB from DRAM base |
| U-Boot DTB/script staging guard | `0x4fa00000..0x50000000` | 250–256 MiB from DRAM base |
| XNU load and allocator arena | `0x50000000..0x57400000` | 256–372 MiB from DRAM base |

These checked ranges do not overlap or approach QEMU's `0x60000000` RAM end.
The [PinePhone manual](https://files.pine64.org/doc/PinePhone/PinePhone_User_Manual.pdf)
specifies 2 or 3 GiB of LPDDR3; the SPL's 3072 MiB result identifies the
current board variant for this test, while the layout uses less than 512 MiB.
PINE64's [FAQ](https://pine64.org/documentation/PinePhone/FAQ/) associates
the postmarketOS Convergence option's 32 GB eMMC with 3 GB RAM, consistent
with that observed SPL size.
The A64's 3 GiB address aperture is a maximum, not a promise that every
PinePhone has 3 GiB installed. A 2 GiB board ends at `0xc0000000` exclusive;
the current layout fits either variant. The same numeric value is XNU's
virtual kernel base in this handoff, but virtual and physical addresses are
different address spaces. The physical bundle loads its board
DTB at `0x4fa00000`; the validator now reserves the remaining pre-XNU window
as a guard for U-Boot staging. The reviewed restored FIT loads U-Boot proper
at `0x4a000000` with a 410,640-byte payload, inside its reserved 1 MiB
window. The restored
[U-Boot 2020.07 sunxi layout](https://raw.githubusercontent.com/u-boot/u-boot/v2020.07/include/configs/sunxi-common.h)
places its default FDT/script addresses there, plus the SPL DRAM stack and
BSS near `0x4fe00000..0x50000000`. This does not establish U-Boot's dynamic
relocation, heap or firmware reservations on a particular cold boot.
The 512 MiB QEMU backing is sufficient for this bounded direct handoff, but
does not model the phone's full 2/3 GiB DRAM. For example, current upstream
`pinephone_defconfig` places its optional persistent-store area at
`0x61000000`, beyond QEMU's `0x60000000` end. A full U-Boot/board boot in QEMU
needs a measured firmware reservation map and a RAM size matching the board
variant; the direct handoff does not exercise that path. Paused QEMU probes
with `-m 2G` and `-m 3G` successfully advertised those sizes in their runtime
FDTs, but did not boot XNU or validate a complete PinePhone peripheral model.
The separate Apple boot arguments still advertise 116 MiB to XNU. The
[memory-layout record](../validation/pinephone-memory-layout-2026-09-25.json)
pins the current bundle check and its limits.
The [PinePhone U-Boot configuration](https://github.com/u-boot/u-boot/blob/master/configs/pinephone_defconfig)
uses SPL with stock LPDDR3 parameters and a 552 MHz DRAM clock. The real
loader must train DRAM before these addresses work; the direct QEMU handoff
starts with RAM already backed and does not test DRAM initialization. The
single restored page and kernel progress establish useful access at sampled
addresses, not whole-memory integrity or all bootloader reservations.
The restored diagnostic U-Boot build sets `CONFIG_SUNXI_DRAM_MAX_SIZE` to
`0xc0000000` (3 GiB), but the bounded direct U-Boot probe stopped before it
printed a runtime DRAM size. The SPL's 3072 MiB return is therefore the
current board's training report, not yet proof that this QEMU cold-boot path
or U-Boot proper has handed all 3 GiB to XNU. The kernel still receives only
the reviewed 116 MiB boot-argument arena.

A separate [SPL entry control](../validation/pinephone-memory-layout-2026-09-25.json)
staged the eGON image at A64 SRAM A1 `0x10000` and entered its configured
`0x10060` address with a snapshot eMMC. This still bypasses the Allwinner
BootROM. Before QEMU patch 41, with security disabled, SPL executed until
its descending stack first wrote `0x51ec4` in SRAM A2
(`0x44000..0x53fff`), which the partial machine had not mapped. With
security enabled, the SPL entry was hidden by QEMU's secure low-pflash view
and failed even earlier. The restored
[U-Boot sunxi configuration](https://raw.githubusercontent.com/u-boot/u-boot/v2020.07/include/configs/sunxi-common.h)
places its initial stack pointer at `0x54000`, the **exclusive end** of A2, so that
address itself does not require RAM. These are two board-model gaps, not a
finding that the PinePhone DRAM address or XNU arena is wrong.
Patch 41 maps A1 and A2 into the secure and normal views. The same bounded
SPL entry now passes both early memory accesses and reaches
`clock_init_safe()`. Patch 43 models its PLL6 lock transition, so the
unchanged SPL now enters DRAM controller setup. Its first unmet wait is
`PGSR_INIT_DONE` at physical `0x01c63010`; QEMU currently has no DRAM
PHY/controller model there in the patch-43 run. Patch 44 adds a strict
nominal handshake for the unchanged SPL and reaches the rank-size probe.
Because QEMU's flat RAM lacks controller-geometry aliasing, U-Boot infers a
4 GiB first rank and attempts the second rank at `0x140000000`, outside the
A64 DRAM aperture. No capacity is reported; MMC discovery and U-Boot
relocation remain unobserved. See the
[SPL entry record](../validation/pinephone-qemu-uboot-spl-2026-09-25.json)
and [DRAM handshake record](../validation/pinephone-qemu-dram-handshake-2026-09-25.json).
The [A64 manual](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
describes SRAM C as `0x18000..0x3ffff`. The
[linux-sunxi experimental map](https://linux-sunxi.org/A64/Memory_map)
narrows its working span to `0x18000..0x32fff` and reports
`0x33000..0x3ffff` as read-as-zero/write-ignored. That correction is not a
whole-range measurement on this phone. It also identifies sparse ARISC
exception-vector space at `0x40000..0x43fff`, separate from A2 RAM at
`0x44000..0x53fff`; mapping all low addresses as contiguous RAM would hide
real boot failures. The [independent audit](../validation/pinephone-memory-layout-2026-09-25.json)
pins these source and measurement limits.

A read-only QEMU probe attached the staged eMMC image with snapshot mode and
entered U-Boot proper directly at `0x4a000000`. It printed the PinePhone 1.2
identity, then faulted on a reservation write at `0x03fd4f80`, below DRAM.
The SPL and BootROM handoff were absent in that probe, so no cold-boot DRAM
relocation, stack, heap or FDT reservation was measured. The image's backing
hash matched before and after. See the [U-Boot probe record](../validation/pinephone-qemu-uboot-emmc-2026-09-25.json).

One private GIC module experiment also exposed a fixed-address collision:
`0x506e0000` is the current handoff's initial translation-table base, so
placing executable bytes there failed after XNU initialized its tables. A
bounded follow-up used the verified unused part of the timer loader's
`0x506d0000..0x506e0000` slot. The next bundle revision needs an explicit
nonoverlapping module allocation, not an assumption that unoccupied bytes
near the kernel remain free.
A focused layout regression now accepts a 4 KiB timer load at
`0x506d0000` and a separate 32 KiB GIC load at `0x506d8000`, while rejecting
the old full-slot timer overlap and a GIC load at the initial table base.
This validates the proposed address split; the shared physical boot bundle
has not yet adopted it. A read-only check of the current physical bundle
manifest verified all staged hashes and its load layout; it still contains
the full 64 KiB timer reservation and no GIC module.

`0x40000054` in the abort is a **virtual** commpage address. QEMU's active
XNU page tables point it through a valid L1 coarse descriptor `0x50989001`
and L2 entry `0x5096a02e` to physical DRAM page `0x5096a000`. The abort's
DFSR is `0x6`, a level-2 access-flag fault. After VM setup, A53
`SCTLR.AFE` is set, while that ARMv6-era PTE has AP[0] clear. The
[Cortex-A53 register definition](https://documentation-service.arm.com/static/5e9075f9c8052b1608761519)
defines how AFE changes interpretation of AP[0]. An isolated QEMU control
clears AFE, retains the CP15 barrier enable, and synchronizes the TLB. The
same PTE then reads successfully, the 111-byte Darwin receipt remains intact,
and no synchronous fault recurs during a 40-second observation. The scanout
does not advance in that interval, so this is an MMU compatibility result,
not a full boot. This direct QEMU control has no virtual storage drive
attached, so it cannot reach root-volume mount. The
[AFE control record](../validation/pinephone-qemu-afe-2026-09-25.json)
pins its bounded run and inputs. The same 12-second check passes when the
original [A53 helper](../platform/native/pinephone-xnu-a53-mmu/README.md)
is linked into the private after-VM hook; the kernel binary remains unchanged.

## Snapshot-card QEMU frontier

A 75-second direct-handoff control attached the existing 31 GB eMMC image
with QEMU `snapshot=on`. Its full SHA-256 matched before and after; all other
inputs were unchanged. The 720 × 1440 scanout memory contains the original
`iBoot version` and prelinked-module text plus the diagnostic color bands.
QEMU's separate 320 × 480 `screendump` remains black, and UART output is
empty. The private first-line receipt still records 111 original bytes.

At the stop capture, the CPU is in nonsecure IRQ mode at `0xc066378c` with
interrupt ID 30 in `r6`. This instruction is the unhandled-ID loop in the
legacy `a53_xnu_irq_handler`, whose normal path accepts SGI 1. The run
records 36 IRQ entries and no Data Abort. The nonsecure timer module had
installed its callback, but a later legacy `_ml_install_interrupt_handler`
registration overwrote the CPU callback slot with that SGI-only handler.
Root media, launchd and the graphical setup screen were not observed in this
direct route. The [snapshot-card record](../validation/pinephone-qemu-irq-frontier-2026-09-25.json)
pins the command, CPU state, native scanout and unchanged card hash.

A separate 12-second QEMU control redirected that private kernel binding to
the source-built combined handler. The tracked handler reads one GIC IAR,
routes PPI 30 and SGI 1, and EOIs the full IAR on each handled path. The
control recorded 51 timer IRQs and 51 returns, preserved the original
111-byte first-line receipt and readable commpage, then reached
`AppleS5L8900XEdgeIC::start`. Its next abort is virtual `0xef6a9000`,
corresponding to unmapped Samsung MMIO at physical `0x02a02000`. This is
progress past the interrupt loop, not a root mount. The SGI 1 path passed
cross-built ABI inspection but has not been exercised in this QEMU run; a
physical firmware Group 1 route is also unverified. The
[IRQ-routing record](../validation/pinephone-qemu-irq-routing-2026-09-25.json)
pins the private control and source-built result. The combined AFE/IRQ
bundle subsequently ran on the phone, but its visible text alone did not
establish interrupt delivery or the QEMU EdgeIC fault.

An instruction trace pins the EdgeIC abort to the driver's first register
store at `0xc0495a38`. It writes virtual `0xef6a9000`, translated to the
unmapped physical `0x02a02000`, before the driver can publish its interrupt
controller. The staged Apple tree maps an S5L8900 child offset `0xe02000`
through its `arm-io` parent at physical `0x01c00000`. Its old `vic` and
`edgeic` entries are different hardware from the modeled A64 GIC. The
earlier `secure=off` QEMU route exposed inherited `virt` pflash in the low
address region, so its later launchd progress does not establish working
Samsung controller behavior.

One ignored, private diagnostic tree omits the absent EdgeIC and its two
direct Samsung interrupt consumers, `h264bpd` and `prng`, with no new
phandle errors. It reaches `AppleS5L8900XGPIOIC::start` and then faults on
the first old GPIOIC register store at virtual `0xef6aa0c0` / physical
`0x036000c0`. This is evidence of the next dependency, not a repair or a
boot milestone. The [legacy-MMIO record](../validation/pinephone-qemu-legacy-mmio-frontier-2026-09-25.json)
pins both traces. Native A64 interrupt and GPIO providers are required.

The new source-tracked [GIC provider](../platform/native/pinephone-xnu-gic/README.md)
checks real distributor/CPU-interface mappings and rejects every peripheral
vector operation until it has a proven route. A private Apple-tree copy now
adds a uniquely named A64 GIC child with a matching phandle; its only missing
reference is the same pre-existing power-gate reference as the source tree.
The [GIC tree record](../validation/pinephone-gic-tree-2026-09-25.json)
pins its hashes. A later [bounded private QEMU run](../validation/pinephone-gic-runtime-2026-09-25.json)
observed 37 AppleARMIO child nubs, one matching GIC child, mapped GICD/GICC,
and named controller publication through the original 4A102 IOKit runtime.
No peripheral vector was delivered; the old EdgeIC consumer still faults.
The [PH4/PH11 PIO core](../platform/native/pinephone-xnu-input/README.md)
has a host-tested, pin-preserving MMIO boundary for the PinePhone touch wiring.
It has not been connected to Goodix I2C, XNU HID, or the QEMU PH interrupt
model. Neither source slice has run on the phone.

The [evidence record](../validation/pinephone-native-continuing-2026-09-25.json)
pins the private build, QEMU report, phone staging, camera frames and
observation. Firmware-derived binaries and photos remain in ignored private
`work/` directories.

## Acceptance tests proposed at this earlier frontier

The immediate boot path is UART-first. Keep the stage034 eMMC bundle as the
measured baseline: its display blob is already part of the current load and
removing it would create another boot variable. Make no new LCD, GPU, logo,
touch or graphical-QEMU changes while diagnosing this stop. The next physical
change should be one bounded serial phase or exception observation that
preserves the original handler path. Success is an identified post-PMU stop,
then root mount and `launchd` evidence over UART. Revisit display after the
boot path is demonstrated.

1. Give the privately proven named A64 GIC `IOInterruptController` a durable
   module slot, then deliver one real modeled peripheral SPI through its
   measured 4A102 vector API. Replace old EdgeIC/VIC consumers only with
   explicit A64 source mappings. The earlier launchd route uses a different
   `Image`, kernel and boot arguments.
2. Exercise SGI 1 through the combined callback in QEMU and verify the
   nonsecure firmware Group 1 route before physical integration. Keep clock
   registration and root-storage observations separate in the next run.
3. Replace the old GPIOIC service with an A64 PIO/R_PIO service for the
   needed pins, with real pinmux/interrupt provenance and a bounded QEMU
   test. The isolated tree control only found the next fault.
4. Add a bounded physical exception/phase trace that survives a static screen,
   while preserving the continuing console path. Compare the physical fault
   site with QEMU before changing memory or storage adapters.
5. Reach physical root-volume mount and a later original XNU verbose
   checkpoint. Keep one-shot SD recovery and verified boot-file hashes.
6. Extend QEMU through the actual PinePhone display initializer. Its current
   direct AArch32 handoff skips physical SPL/U-Boot/NuttX display setup and
   cannot claim a complete PinePhone cold-boot simulation.
7. After mount and launchd, validate display handoff, native HID
   touch/buttons, writable data and settings persistence. Wi-Fi, audio
   output and modem remain later gates.
