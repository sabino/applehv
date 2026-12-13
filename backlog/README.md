# Implementation queue

Issues are local specifications, not published GitHub issues. The JSON ledger
records their current states; dated substeps below preserve earlier acceptance
and evidence. Current project results are in [status](../docs/51-project-status.md)
and [validation](../docs/19-validation-report.md).

Native PinePhone execution is the delivery target. AHV-019 feasibility and the
bounded AHV-024 early handoff are now complete; the physical N45AP system has
accepted touch, pinch, brightness, screenshots and clean reboot. AHV-026 retains the accepted M68AP preservation route. AHV-025 retains the
measured performance results and pending startup follow-up. AHV-020 remains a separate partial-QEMU model
workstream, including early-reset and SPI2 failures. AHV-004 still requires the
full M68AP iPhone profile. KVM/EL2 and Android remain optional research; their
older dependencies do not block the native route.

The current owner-requested work is **AHV-033**: iPhone1,1 3.1.3 inspection,
QEMU bring-up and a visible twelve-second boot-selector core. Extraction and
selector host/browser tests are complete. The adapted 7E18 kernel now reaches
the wait for `disk0s1`, with reused timer/RTC sources and a new mapped UART
backend. The next gate is the changed storage ABI and an isolated read-only
root mount, followed by userspace and physical selector integration. Further
AHV-032 Camera work is deferred at the owner's request.
[Execution and next acceptance](../docs/104-iphone-3.1.3-qemu-entry.md).

## AHV-001: Build pinned Linux QEMU baseline

Priority: P0. Dependencies: none.

Acceptance: Capture clean source identity, configure/build log, executable hash and machine help; no firmware required.

Paths: `docs/12-qemu-integration.md`, `applehv/data/qemu-lock.json`

## AHV-002: Inventory authorized upstream-baseline inputs

Priority: P0. Dependencies: none.

Acceptance: Record exact 3A101a input hashes and preparation provenance in private work storage.

Paths: `applehv/firmware.py`, `applehv/manifest.py`

## AHV-003: Reproduce baseline guest-rendered UI and input

Priority: P0. Dependencies: AHV-001, AHV-002.

Acceptance: Two documented runs reach genuine guest output and controlled input; capture modifications and limitations.

Paths: `docs/19-validation-report.md`

## AHV-004: Bring up iPhone 1G M68AP build 4A102

Priority: P1. Dependencies: AHV-003.

Acceptance: Verify the original iPhone 1.1.4 archive, compare its board-specific components with same-build N45AP, specify an M68AP boot entry and required devices, and capture the earliest independent M68AP trace. Promote only after a repeatable iPhone userspace run.

Paths: `docs/20-iphone-1g-4a102.md`, `specs/guest/compatibility-matrix.json`

Current substep: the user selected a local iPod touch 1G 1.1.4 / 4A102 boot as the comparison for iPhone 1.1.4. The archive's kernelcache is byte identical across those two products. The N72AP detour was stopped after source/input acquisition; no 2G build or boot was performed. See [the 4A102 iPod experiment](../docs/24-ipod-1g-4a102.md).

The same-build N45AP comparison now reaches interactive SpringBoard through
the explicitly owner-approved local setup-state seed, without impersonating
Apple services. Its physical PinePhone adaptation has accepted touch, offline
Photos pinch, brightness, buttons and clean reboot. This does not complete
M68AP bring-up, network setup, USBMux transport or telephony. Preserve the N45
reference while investigating the distinct iPhone profile. See
[setup findings](../docs/25-legacy-device-setup.md) and
[current status](../docs/51-project-status.md).

## AHV-005: Measure original PinePhone KVM capabilities

Priority: P0. Dependencies: none.

Acceptance: Collect actual board/firmware/kernel identity and capability report; no flashing or guest required.

Paths: `apps/host_probe.c`

## AHV-006: Specify original ARM supervisor conformance tests

Priority: P1. Dependencies: none.

Acceptance: Cite reviewed manuals, define expected register/memory/exception outputs and implement first original test guest.

Paths: `docs/04-virtualization-feasibility.md`

## AHV-007: Run accelerated AArch32 test guest

Priority: P1. Dependencies: AHV-005, AHV-006.

Acceptance: Controlled entry/exit and differential evidence on target, with unsupported semantics enumerated.

Paths: `platform/linux/README.md`

## AHV-008: Run QEMU-virt capability probe

Priority: P1. Dependencies: none.

Acceptance: Capture raw probe output under explicit TCG; keep classification synthetic, not physical.

Paths: `platform/baremetal/qemu-virt`

## AHV-009: Design safe PinePhone firmware handoff

Priority: P2. Dependencies: AHV-005, AHV-008.

Acceptance: Pin platform sources, define memory/EL contract and demonstrate supervised serial/recovery test.

Paths: `platform/baremetal/pinephone-a64/README.md`

## AHV-010: Audit guest interrupt and timer behavior

Priority: P1. Dependencies: AHV-003.

Acceptance: Cited register semantics and isolated tests for reset, mask, edge/level, acknowledge and ordering.

Paths: `specs/guest/n45ap-reference-map.json`

## AHV-011: Specify real NAND persistence boundary

Priority: P1. Dependencies: AHV-003.

Acceptance: Document geometry/abstraction and original-image protection; identify snapshot bypass paths.

Paths: `docs/09-storage-and-firmware.md`

## AHV-012: Add framebuffer and input evidence capture

Priority: P1. Dependencies: AHV-003.

Acceptance: Guest-origin pixel proof, one controlled input comparison and measured presentation limitations.

Paths: `docs/10-display-input-audio.md`

## AHV-013: Design durable snapshot generation protocol

Priority: P2. Dependencies: AHV-011.

Acceptance: CPU/device/storage boundary and interruption tests using original synthetic storage.

Paths: `docs/09-storage-and-firmware.md`

## AHV-014: Choose Android software engine packaging

Priority: P2. Dependencies: AHV-004, AHV-012.

Acceptance: Record engine/license/lifecycle decision and benchmark on a named device before implementing an APK.

Paths: `platform/android/README.md`

## AHV-015: Decide acceleration go/no-go

Priority: P1. Dependencies: AHV-007, AHV-010.

Acceptance: Written decision backed by conformance and end-to-end results, not CPU-name inference.

Paths: `docs/04-virtualization-feasibility.md`

## AHV-016: Promote next legacy machine/build candidate

Priority: P3. Dependencies: AHV-004, AHV-010, AHV-011.

Acceptance: Verify exact board/build identity, document differences and regress accepted builds.

Paths: `applehv/data/machines.json`

## AHV-017: Harden parser and manifest boundaries

Priority: P1. Dependencies: none.

Acceptance: Add bounded malformed-input generation, race assumptions, format coverage and no new dependencies without review.

Paths: `applehv/firmware.py`, `applehv/manifest.py`, `tests/test_tooling.py`

## AHV-018: Review distribution and upstream licenses

Priority: P1. Dependencies: none.

Acceptance: Document intended distribution, included components and review required before copying upstream code.

Paths: `LICENSE`, `docs/17-security-and-distribution.md`

## AHV-019: Establish native XNU port feasibility

Priority: P0. Dependencies: AHV-003.

Acceptance: Record exact 4A102 source/build availability; trace kernel entry, boot arguments, MMU and platform dependencies; specify original AArch32 tests and choose an evidence-backed native kernel adaptation approach before implementation. Static symbol lookup alone does not complete this gate.

Current progress: scoped Apple source inventory, exact kernel version, Ghidra platform-function inspection, SD diagnostic-image proposal and touchHLE reference assessment. The declared entry and early MMU/CPU path are recorded in `docs/22-kernel-entry-contract.md`, supported by a tested Mach-O thread-state decoder. VM setup, PPMR initialization/reset and Samsung timer/IRQ accesses are traced. Original AArch32 supervisor tests now boot on QEMU's A53 model with six normal checks and an unexpected-fault control passing; the PPMR read raises Undefined. See `docs/23-aarch32-cpu-tests.md`. Actual loader state, source/build reconstruction, complete CPU compatibility and physical execution remain open.

Paths: `docs/21-pinephone-native-port.md`, `docs/22-kernel-entry-contract.md`, `docs/adr/009.md`, `specs/host/pinephone-a64.json`, `applehv/firmware.py`

Follow-up: a live hello-world demo now writes to a Device-mapped UART from AArch32 with the MMU on, bringing the normal CPU checks to seven. `bash scripts/demo_cpu.sh` reboots the diagnostic on Enter. This tests one native-style MMIO mapping without changing the PPMR fault result; XNU adaptation and phone boot remain open.

## AHV-020: Establish a local PinePhone QEMU platform contract

Priority: P0. Dependencies: AHV-008. Native XNU adaptation also depends on AHV-019.

Acceptance for the first slice: build a clearly incomplete QEMU A53 machine that runs the same original boot probe through a PinePhone-compatible FDT, reports its UART output, and exposes the green/blue LED GPIO state. Use synthetic MMIO tests plus a bounded CPU run. Do not classify QEMU `virt` foundations as an accurate A64/PinePhone machine.

Later acceptance: replace the virtual foundation with modeled A64 ROM/SPL handoff, GIC/timer, clocks, storage, PMIC, display and touch sufficient to boot an adapted XNU image; compare behavior against the physical phone. Keep iPod N45AP and iPhone M68AP reference runs separate from that platform model. A phone userspace boot, Wi-Fi, modem and an eMMC test image are subsequent gates, each requiring its own evidence.

Second slice: A64 GIC distributor and CPU-interface windows now reach QEMU's GICv2; an original AArch64 EL1 probe handles the physical timer interrupt through PPI 14. Nine QTest observations, a bounded IRQ run and the earlier LED/serial CPU probe pass. This is QEMU-only evidence. GIC-400 virtualization windows, physical timer frequency, AArch32 guest IRQ handoff and the remaining board devices are open. See `docs/27-pinephone-qemu-platform.md` and `validation/pinephone-qemu-irq-2026-09-24.json`.

Third slice: an original AArch32 SVC payload, reached from the ARM64 Image handoff, also handles timer PPI 14 through the A64 GIC windows. This closes a basic 32-bit privilege/IRQ experiment, not XNU entry or MMU/cache adaptation. The physical timer frequency and other board devices remain unverified. See `validation/pinephone-qemu-a32-irq-2026-09-24.json`.

Fourth slice: the AArch32 payload now enables a short-descriptor MMU, identity-maps QEMU RAM and reaches UART/GIC through a translated Device section before handling the timer IRQ. The userland/kernel port still needs XNU's actual mappings, cache model, PPMR replacement and board drivers. See `validation/pinephone-qemu-a32-mmu-2026-09-24.json`.

Fifth slice: a GDB capture records the real N45AP 4A102 iBoot-to-kernel registers and boot-argument page. A bounded QEMU diagnostic relocates the unchanged common N45AP/M68AP Mach-O into the partial A64 machine and reaches its physical entry and virtual `_arm_init` with either Apple board tree. The first frontier is the ARM1176 PPMR Undefined exception; the following null data abort is in exception handling. This is kernel execution, not a boot. Next acceptance is an A53-specific replacement for that CPU/platform dependency, followed by the next measured frontier. See `docs/28-pinephone-xnu-entry.md`.

Sixth slice: the live N45AP iBoot handoff tree has populated CPU clocks; both archived 4A102 board trees have zero clock placeholders. The bounded tree reader reports 6 MHz timebase in the live iPod run. A private PPMR-read substitution confirms the archived tree reaches a clock panic while the live tree gets past it, but is not a native fix and produces no console or OS boot. M68AP's live tree and an A53 reset/memory-attribute path remain missing. See `docs/29-live-apple-device-tree.md`.

Seventh slice: an original AArch32 A53 routine reads the architectural 64-bit physical counter and arms/disarms the EL1 physical timer. The short-descriptor MMU probe confirms ordered counter values before and after timer IRQ 30 on the partial PinePhone QEMU machine. Static kernel inspection identifies the four 4A102 timebase callback slots. The observed QEMU 62.5 MHz clock differs from the live N45AP 6 MHz declaration; no callback integration or native kernel boot is claimed. See `docs/30-a53-timebase-boundary.md`.

Eighth slice: a source-tracked byte-preserving tree preparer derives a private N45AP/A64 diagnostic with the QEMU timer frequency and UART address. The unchanged 4A102 kernel still reaches its PPMR fault. A separate private staged-memory copy with temporary PPMR and UART substitutions printed 239 bytes of real XNU early console text through modeled A64 UART0, then made no further UART progress. The timer, interrupt and reset paths remain Samsung-specific, and the work copy is not a native port. See `docs/31-pinephone-xnu-console-diagnostic.md`.

Later diagnostic: a source-tracked byte-preserving editor removed only the Samsung `power` node from a private N45AP tree copy and updated the boot-argument tree length. The existing staged-memory XNU run advanced past the power stall through additional IOKit starts and entered the Samsung flash-controller path. A later diagnostic showed the page-stepping Data Aborts persist without the flash nodes, so they cannot be assigned to storage MMIO from the trace alone. The next native driver acceptance is an A64 MMC/eMMC model and XNU block-device interface, first with synthetic data. This is not a root mount or a usable image. See `docs/35-pinephone-xnu-power-and-storage-gate.md` and `docs/40-pinephone-xnu-storage-isolation.md`.

MicroSD slice: QEMU's existing Allwinner SD host model is wired at A64 MMC0 `0x01c0f000` and SPI 60. A disposable synthetic card completes CMD0 and asserts the expected GIC pending bit; original ARM64 and AArch32 boot/timer probes regress cleanly. See `docs/36-pinephone-qemu-microsd-contract.md`.

CPU storage slice: an original AArch32 probe now runs under the partial QEMU machine with its MMU on, takes MMC0 interrupt ID 92, and checks all 512 bytes read from a synthetic card through FIFO. A one-byte corruption produces one mismatched word and a rejected result. A64 timing, DMA, MMC2 eMMC, an XNU IOKit block driver and root mount remain open. See `docs/37-pinephone-a32-mmc-sector-probe.md`.

GPT transport slice: a returning AArch32 IRQ vector and original MMC PIO transport complete three CMD17 reads on a disposable GPT card. The guest validates a sector, primary header CRC and first entry fields. Changed data, header and entry inputs each produce a distinct rejected result. This is CPU-side QEMU evidence; the next AHV-020 acceptance remains an XNU IOKit block device and its partition matcher, without binding the Samsung flash node. See `docs/39-pinephone-a32-mmc-gpt-transport.md`.

Storage-node isolation slice: the private N45AP tree contains distinct FMC and RSECC siblings both named `flash-controller0`. The source-tracked preparer selects each by exact compatible property, omits them only in a hash-pinned diagnostic copy and updates the boot-argument tree length. XNU passes the flash startup and last prints an MBX initialization line. With or without a synthetic SD card, UART stops at the same point; no XNU block device, root mount or launchd is observed. This locates a new visible frontier without proving that MBX is the sole cause. Implement the MMC-to-IOStorageFamily adapter and investigate the MBX path before claiming XNU boot. See `docs/40-pinephone-xnu-storage-isolation.md`.

XNU interface research: Apple's `IOStorageFamily-89` source checkout is pinned outside the MIT tree; its bundle version 1.5.2 matches the prelinked family shown by the 4A102 kernel diagnostic. Ghidra confirms the embedded block-device class size and `Generic` matching property, then identifies provider vtable slots for capacity and the older 64-bit asynchronous read/write overload at `0x3a0`. This embedded call differs from the public source's newer attributes-pointer overload; the ARM call sites now determine the adapter target. Remaining pure virtual methods and calling conventions require verification. See `docs/38-xnu-933-storage-adapter-boundary.md`.

Block-device vtable slice: all 24 consecutive entries from `0x34c` through `0x3a8` in the private 4A102 `IOBlockStorageDevice` base table now match a source-tracked, hash-pinned ABI map. The 19 entries from `0x354` through `0x39c` call `___cxa_pure_virtual`; their declared order includes block geometry, media state, removal and write protection. A synthetic changed-slot test fails as intended. This reduces the adapter ABI uncertainty but is not an XNU driver or IOKit attach. Module registration, memory descriptors and completion convention remain the next implementation work. See `docs/41-4a102-block-device-vtable.md`.

Paths: `scripts/check_qemu_pinephone_contract.py`, `docs/27-pinephone-qemu-platform.md`, `integrations/qemu-ios/patches/`

MMC persistence slice: the original AArch32 transport now writes a synthetic sector through CMD24. A verifier rejects its initial contents, then a writer and a new verifier process pass. Whole-card hashes prove only the target sector changed and the read-only boots preserved it. This establishes clean-process persistence in QEMU, with no XNU driver, filesystem or real eMMC involved. The next acceptance remains the original IOKit adapter and partition discovery. See `docs/42-pinephone-mmc-persistence.md`.

Native calendar slice: a longer unchanged-input run identifies two finite 30-second IORTC waits before root discovery. An original read-only A64 RTC model and original UTC reader, connected by private platform substitutions, initialize calendar time and reach the `disk0s1` wait within a five-second deterministic test. Invalid calendar input panics. No fake IORTC resource is published. See `docs/43-pinephone-native-calendar.md`.

Storage ABI slice: original ARM and Thumb CPU receivers verify the legacy completion bridge, including split 64-bit count placement, r9 preservation, NULL action and an ordinary-EABI negative control. Next acceptance is a concrete original MMC IOKit provider with truthful geometry/media state, a real memory-descriptor read and exactly one completion, then IOStorageFamily partition discovery from the synthetic GPT card. A native filesystem mount and physical storage remain later gates. See `docs/44-legacy-storage-completion-abi.md`.

Native MMC read slice: the original named class now registers through verified legacy meta-class APIs. Explicitly loading the existing prelinked IOStorageFamily dependency initializes the previously absent parent class; the embedded driver then matches the `Generic` nub. MMC0 CMD17, real descriptor copies and deferred legacy completions succeed for 39 reads. XNU's GPT matcher registers the synthetic partition and reports `BSD root: disk0s1`. Damaging both GPT signatures causes GPT rejection and an observed protective-MBR fallback. The synchronous completion prototype exhausted its stack after 17 reads; the final code queues callbacks through XNU thread calls and passes the same one-sector workload. No HFS root mount or userspace boot occurred. Next acceptance: build an isolated root-volume image with verified capacity and mount it through the original provider, then implement writable data and stress concurrent requests. See `docs/45-pinephone-native-mmc-storage.md`.

AHV-020 HFS progress: a checked 512 MiB GPT image carries the byte-preserved iPod 4A102 HFSX root; native MMC completes 80 reads and `vfs_mountroot` returns success. Root-vnode installation and launchd remain blocked at the pending Apple platform secure-root handshake. Next acceptance is the actual platform callback and init-loader path, not a fabricated success return. See [chapter 46](../docs/46-pinephone-hfs-root-mount.md).

AHV-020 crypto/userspace progress: an original explicit-key software AES service completes the original platform handshake, installs the root vnode and reaches the init-program loader. PID 1 executes real dyld code at EL0 and passes its first-use VFP trap. Full userspace startup remains unvalidated; the next acceptance is the init executable's own entry/main path and its first unresolved dependency. See [chapter 48](../docs/48-pinephone-native-software-aes.md).

The extended native crypto run ends with `MACH Reboot`; trace its caller/status before claiming successful launchd startup. The first-use VFP operation itself completes correctly after the kernel handler.

Closer UART inspection confirms mount, mount_hfs, launchctl and nvram execute before the reboot. Investigate the missing mount target/data-volume requirement and the native provider's read-only contract; the current card contains only the root volume.

The original fstab explicitly requires `/dev/disk0s2` as writable HFS at `/private/var` (`noexec,nodev`); that mountpoint exists but the test GPT has no partition 2. Next storage acceptance: initialized data volume plus genuine native XNU write/readback across a fresh process, followed by a complete mount attempt. Preserve the root image and keep physical storage untouched.

AHV-020 writable-storage progress: native queued MMC writes and an HFS data partition reach original launchd `BOOT_TIME` on the partial PinePhone QEMU platform. Strict complete-capture validation and fresh-process readback remain next storage gates. Actual guest framebuffer scanout remains the next visible-output gate. In parallel, the source-port evaluation must establish an ARM build and 4A102 ABI compatibility before replacing 933. See [storage evidence](../docs/49-pinephone-writable-storage.md) and [source candidates](../docs/50-xnu-source-options.md).

AHV-020 storage follow-up: the complete-capture checker and fresh-process sector readback now pass; 53 sectors saved by the prior process are observed unchanged on initial reads. Filesystem-integrity and application-setting persistence remain later gates.

AHV-020 visible-output acceptance: original XNU verbose text and launchd BOOT_TIME now appear through a tested QEMU guest-RAM scanout. Current next gate is stable userspace and its graphical/input dependencies; physical DE/DSI/panel support remains separate. See [chapter 52](../docs/52-pinephone-native-framebuffer.md).

AHV-020 observability follow-up: the original console tee captures the video-console text externally in two bounded native runs. A paused snapshot confirms SpringBoard with five threads, main-thread condition wait and a separate ambient-light I2C wait. Next acceptance is a captured CLCD/MBX startup frontier and the SpringBoard wait's caller, followed by a truthful native driver fix and observed registration/UI progress. Existing RootDomain/missing-path messages also occur in the reference. See [chapter 53](../docs/53-native-console-capture.md). [Mali acceleration](../docs/54-mali-acceleration-options.md) remains a later measured rendering option, not a prerequisite for this diagnostic.

## AHV-025: Native spinlock speed

Priority: P0. Dependency: AHV-024. In progress.

The original helper/installer and launch wrapper pass host and original-process
QEMU controls. Launch callbacks replace the delayed PID scan, and the current
physical session records 35 installations beginning before the UI. The user
reports working interactions and a faster feel after waiting, but slower
initial boot behavior. Paired physical OFF/ON replay records frame gaps, actual
timer lateness and SWP rates. Traps fall sharply, while mean frame gaps show
little consistent change. Startup diagnosis, matched app-open latency and
forced live contention/SMP remain pending; keep this issue in progress. Historical idle trap reduction is not
an app-speed multiplier.

Paths: `platform/native/pinephone-xnu-compat`,
`scripts/build_pinephone_spinlock.py`,
[spinlock acceptance](../docs/90-pinephone-spinlock-speed.md).

## AHV-026: Separate M68AP preservation profile

Keep N45 bootable while integrating an independent iPhone root/data disk and
boot entry. QEMU and the phone reach the stock activation/emergency screen.
The user confirms slider/information-panel touch; physical clean reboot, full
data fsck 0 and original/N45 hash checks pass. Home screen, Camera Roll,
screenshot saving and missing phone peripherals remain open. See
[profile evidence](../docs/91-pinephone-m68ap-profile.md) and
[activation research](../docs/92-iphone-offline-preservation-research.md).

Original generic transaction checks and the separate synthetic physical-CPU
probe are registered in [Chapter 93](../docs/93-synthetic-transaction-validation.md).
That probe does not establish activated UI or native XNU VM acceptance.
