# 70. Reserved physical scanout and native XNU console

AHV-023 makes the display allocation independent of the initializer's image
and allocator, then checks the real kernel's video-console ABI against that
same geometry in QEMU. It does not establish physical XNU execution.

## Ownership and boot record

| Owner | Half-open physical range |
| --- | --- |
| NuttX image, overlays and heap | `0x40000000..0x43000000` |
| Original A32 handoff | `0x43000000..0x43010000` |
| A32 stack | `0x430f0000..0x43100000` |
| AHFB descriptor page | `0x43200000..0x43201000` |
| Reserved base scanout | `0x47c00000..0x47ff5000` |
| QEMU FDT window | `0x48000000..0x48010000` |
| Existing XNU arena | `0x50000000..0x57400000` |

The framebuffer's visible 720×1440×4 bytes occupy `0x3f4800`; its page-rounded
reservation is `0x3f5000`. AHFB describes the visible allocation, while the
loader plan reserves the full page envelope. This matters because the original
kernel's I/O mapper rounds its mapping to pages. The two transparent overlay
buffers remain in the reserved NuttX image region and must also remain alive
while DE uses them.

`applehv.pinephone_boot_layout.validate_boot_layout` checks the complete
4 KiB boot-argument record, initializer extent, separate allocator arenas,
scanout geometry, tree pointer/size, and all supplied staged loads against the
initial table allocation. It rejects conflicting modules or data above the
initial allocator frontier. The caller must supply every staged load and
verify file contents/hashes separately; a passing plan is not a boot result.

The observed private console plan passes in
`work/native-console-720-layout-check.json`: kernel at `0x50000000`, tree at
`0x50670000`, boot arguments at `0x50678000`, adapter at `0x50680000`, and initial
tables at `0x506c0000`. The first entry clears `0x5000` table bytes; the observed
early VM path consumes eight more 4 KiB pages. These are initial reservations,
not a claim about all later XNU allocations.

A future physical loader should preload these private blobs with bounded FEL
writes while DRAM is available and before NuttX starts. NuttX does not need to
copy them: its existing identity map ends at `0x48000000`. Relocating the kernel
into that smaller map is unnecessary for a FEL-preloaded handoff. The Apple
flat tree and the QEMU/PinePhone FDT are distinct inputs.

## Physical reserved-buffer result

NuttX patch 0017 points the base plane at `0x47c00000` from initial DE setup;
it does not introduce a late register rewrite. It explicitly zeros and cleans
the fixed allocation before DE can fetch it. All former array-size expressions
use the full visible byte count, avoiding pointer-size truncation. The monitor
accepts only the reviewed base and visible length. The initializer shrinks to
5,994,272 bytes because its former 4 MiB BSS framebuffer is no longer included.

Physical run 017 executes Image SHA-256
`bedc1e5a530a3c77da705a595e8edd60e67bf016c846241313470f205b050e29`.
Retained stages 66 and 67 independently report DE channel1 base and the CPU
framebuffer pointer as `0x47c00000`. Stages 73→80→81→82→83 then confirm the
A64-to-A32 transfer and both draws. The camera shows the A32 output at frame 059.
All 147 journal records are committed with no missing/torn slots. Watchdog
recovery completes in 16.909 seconds and the saved SRAM page is restored.
The phone remains in FEL; no SD/eMMC sectors were written.

The same monitor and A32 payload pass QEMU run
`work/a32-reserved-scanout-qemu-001`: valid entry plus rejection of an invalid
HVC, descriptor version, and the previous unreserved framebuffer address.

## Real kernel at panel geometry, in QEMU

`work/native-console-720-001` keeps its recorded native kernel and adapters
unchanged and alters only boot-video geometry to PA `0x47c00000`, display 0,
stride 2880, width 720, height 1440, depth 32. No virtual SD is attached. Original
XNU console writes appear in the reserved buffer, its rounded tail remains
untouched, and input hashes are unchanged. This proves the video boot-record
and original console support the physical panel geometry in this CPU model.

The unrestricted 12-second observation later faults in AppleH1CLCD::start,
which has no display adapter in this early-console stage. Its final framebuffer
contains the original panic text; it is not evidence of a usable graphical OS.
The native reference and its working snapshots remain separate and unchanged.

The earlier capture `work/native-console-720-marker-iboot` pauses after the
`iBoot version:` line. Its framebuffer visibly contains the Darwin banner,
VM startup and iBoot text, with no MMC-bootstrap or AppleCLCD-start marker.
Stopping at the first Darwin UART line was too early: the video framebuffer
had not yet been populated.

The original bounded matcher in `platform/native/pinephone-xnu-console/boot_guard.c`
now recognizes the complete line, including the original console's CR/LF
sequence. Its private callback forwards serial and video output before parking.
Run `work/native-console-720-guard-run-002` verifies the guest actually parks
at `c06a0180` (the WFE loop), with PSR `0x200001f3` and IRQ/FIQ masked.
The framebuffer has 20,319 nonzero bytes through row 111; neither MMC bootstrap
nor AppleH1CLCD startup executes. No SD drive is attached. Host tests cover
line-prefix matching, CR/LF, sticky results and line/total output bounds.
This makes the stopping point reproducible; it does not make earlier MMIO safe.

## Remaining physical kernel gate

The display geometry is ready, but the current kernel clock adapter needs a
hardware-correct interrupt path. `pinephone-xnu-a53-timer/timer.c` programs
GICC_CTLR=15, expects that value back, and routes physical timer PPI 30 through
Group 0/FIQ. The QEMU route uses `secure=off`; NuttX hands off as nonsecure EL1.
The [Arm GICv2 architecture specification, sections 4.2 and 4.4.1](https://www.cl.cam.ac.uk/research/srg/han/ACS-P35/zynq/arm_gic_architecture_specification.pdf)
defines different secure/nonsecure register views and limits nonsecure access
to Group 1 controls. The current adapter cannot be assumed correct on the
physical GIC-400. The early console trace already takes FIQ and IRQ before the
selected stopping line, so that line alone does not avoid the mismatch.

The physical entry must also retire NuttX's virtual timer/PPI 27 before the new
kernel unmasks interrupts. An observed early write to UART0+0x28 in QEMU is
still unimplemented: physical address `0x01c28028`, value `0x10019`, before the
first console marker. Its original Samsung initializer path must be bypassed
or replaced with reviewed A64 UART setup. DAIF masking alone does not retire
inherited timer state: mask/disable both CNTV and CNTP and disable their PPIs.
Nonsecure writes to GICD_IGROUPR cannot establish the interrupt security group.
Do not run unrestricted original Samsung drivers on the physical board merely
because the console rendered in QEMU.

Next: verify a nonsecure physical timer/IRQ contract, adapt the XNU clock ABI,
complete the bounded preloaded-kernel handoff, and stop after real readable
kernel startup before progressing into board drivers. Physical XNU, storage,
input and application startup remain unverified.

## Security control and validation

Changing the QEMU machine to `secure=on` exposed a serial-backend collision
before execution. A second bounded control with that backend unbound reaches
the same A32 entry, then faults on early UART MMIO before a measurable timer
route. It cannot isolate GIC behavior. Both runs and the command difference
are retained under `work/native-console-gic-security-001` and `-002`; all
inputs are unchanged and QEMU exits. This reinforces the need to validate
the early hardware path explicitly, rather than treating one machine flag
as a physical interrupt test.

All 17 NuttX patches apply in order to the pinned upstream tree. The final
source suite passes 13 CTests and 265 Python tests. The compact
[evidence index](../validation/pinephone-native-scanout.json) links the physical,
QEMU, build and test results by hash. No physical XNU or touchscreen execution
is established, and no storage sectors are written by these tests.

The next checkpoint verifies the nonsecure timer IRQ route on the actual phone
and removes the measured UART initializer fault in QEMU. XNU clock integration
remains open; see [chapter71](71-pinephone-nonsecure-timer.md).
