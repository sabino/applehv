# Physical MMU transition and virtual kernel entry

**Correction, 25 September 2026:** The later exception-camera analysis in
this historical chapter used an incorrect linear projection. Re-decoding
frames 10–20 with the calibrated curved projection gives
`LR_und=0xc00611dc`, `SPSR=0x800001d3` in all eleven frames. The ARM faulting
word at `c00611d8` is `0xee073f9a`, a legacy CP15 data barrier. The earlier
Thumb/SVC, HFS inline-data, and pre/post-TLBI word conclusions in the sections
below are **superseded**; those exact values and their causal interpretations
must not be used. Restoring `SCTLR.CP15BEN` after `arm_vm_init` made original
Darwin text visible on the physical screen. A continuing no-watchdog attempt
remained static until manual reboot. See [the active milestone](77-physical-first-verbose-milestone.md)
and [new evidence](../validation/pinephone-native-continuing-2026-09-25.json).
The subsequent QEMU `0x40000054` abort was a level-2 access-flag fault,
not an out-of-range DRAM access. The virtual commpage resolves to physical
`0x5096a000`; an isolated A53 `SCTLR.AFE` clear makes the same mapping
readable and eliminates synchronous faults in a 40-second control. See
[chapter 77](77-physical-first-verbose-milestone.md) and the
[AFE evidence](../validation/pinephone-qemu-afe-2026-09-25.json).

AHV-024 remains in progress. Physical run023 confirms that the adapted XNU
entry enables the MMU and reaches the trampoline at virtual `arm_init`.
Later runs024–026 confirm low-alias cleanup, thread/CPU bootstrap and platform
identification. Later camera-visible diagnostics confirmed return from the
linked A53 cache replacement and the original `_pmap_bootstrap` routine inside
`arm_vm_init`. Later CP15BEN tests made original verbose text visible, but
the physical OS boot remains incomplete.
This advances the [earlier entry checkpoint](72-pinephone-bounded-kernel-entry.md).

## Initial measured result (run023)

The verified RAM-only upload006 uses the unchanged one-frame display initializer
and private `native-xnu-mmutrace-003` stage. Run023 records 162 committed events,
with no missing or torn entries. After the handoff, stages are
100, 110, 111, 113, 112. Captured registers are:

| Register | Before MMU enable | At virtual entry |
| --- | --- | --- |
| SCTLR | `0x00d00808` | `0x00d0380d` |
| TTBR0 / TTBR1 | `0x506c0000` | Not captured |
| TTBCR | `2` | Not captured |
| DACR | `1` | Not captured |

The final SCTLR has M set and the checkpoint executes through the kernel's
virtual alias on its new stack. Watchdog recovery takes 16.910 seconds; the
phone returns to FEL and the saved SRAM page is restored and verified. No
storage sectors are written. No console bytes or first-console marker appear.

The current Vimzo frame before execution shows the phone sideways. Inspected
frame060 during execution is the Vimzo standby placeholder; this run therefore
provides no visual confirmation of kernel output. Camera orientation is not
the problem established by these observations.

## Diagnostic mapping and limits

Before enabling translation, the private trace installs one 4 KiB, privileged
RW, execute-never, strongly ordered identity mapping for the reserved SRAM
journal. A coarse table occupies zero padding in the reserved adapter module;
the trace checks the expected initial table and empty descriptors. VA zero
remains unmapped. It issues DSB after installing the descriptors.

At virtual entry, the trace captures SCTLR, then clears the temporary L2 and L1
descriptors through their high aliases, cleans the changed descriptor lines,
and issues DSB/TLBI/DSB/ISB before replaying the original entry prologue.
Register values and condition flags are preserved around the trace.
Cleanup completion was not confirmed in run023; later run024 confirms it. The diagnostic
must not leave the low alias installed through later pmap initialization.

QEMU run `native-xnu-mmutrace-run-003` completes cleanup and reaches the bounded
console: stages 100,110,111,113,112,101,105,106,102, two returning clock IRQs,
no FIQ and 20,319 nonzero scanout bytes. This establishes the diagnostic's
modeled behavior, not physical completion of that path.

The previous trace could not observe after MMU enable. This trace also adds a
mapping and barrier. Its new checkpoint therefore does not establish that the
earlier image failed specifically at MMU enable, or that the barrier alone
fixed a fault.

## Original source additions

`scripts/decode_pinephone_mmu_trace.py` decodes complete, ordered register
snapshots without inferring physical execution, recovery or full boot. Synthetic
tests reject missing, partial, duplicated, torn and out-of-order checkpoints.

The standalone [A53 cache helper](../platform/native/pinephone-xnu-a53-cache/README.md)
reads the actual cache geometry and emits each set/way maintenance operand.
It cross-builds for AArch32; host tests cover all 512 lines of a synthetic
32 KiB, four-way L1 plus direct-mapped and invalid geometry cases. The C implementation remains unintegrated. A separate assembly implementation
was subsequently exercised in a private kernel QEMU run and included in a
physical candidate, as detailed below.

The old cache loop assumes 32-byte lines; the A53 has 64-byte data-cache lines.
This is a genuine adaptation requirement, but not a demonstrated cause of the
remaining stop. The helper's README links the Arm primary-source references.

## Next acceptance

Instrument the interval from the VM-initializer call to its return, including
the diagnostic mapping removal/reacquisition and internal table/cache work.
Then capture the first kernel console callback, complete bounded console text
and returning clock IRQs on the real phone. Keep watchdog recovery and readback evidence. Physical
filesystem access, userspace, touch, audio, Wi-Fi and modem remain later gates.

Machine-readable evidence: [MMU transition](../validation/pinephone-mmu-transition.json).

Source verification passes 15 CTests and 293 Python tests; repository audit passes.


## Physical initialization checkpoints

A second temporary, strongly ordered/XN mapping exposes the journal at a
validated-unused high VA. Its coarse table is in separately reserved adapter
padding. This lets the trace remove the low mapping, invalidate translations,
and record stage114 plus readbacks of both cleared descriptors. The high alias
is used only for bounded diagnostics; it is removed before continuing into
`arm_vm_init`. No new firmware assets or derived instruction patches are tracked.

| Phone run | Measured final checkpoint | Interpretation |
| --- | --- | --- |
| 024 | 115; 168 clean events | Low descriptors read back zero after cleanup; original `_thread_bootstrap` returned |
| 025 | 116; 169 clean events | Original CPU/processor bootstrap returned |
| 026 | 117; 170 clean events | Platform identification and boot-argument parsing completed; stopped deliberately before `arm_vm_init` |
| 027 | 117; 170 clean events | Resumed toward `arm_vm_init`, but terminal return checkpoint118 was absent |
| 028 | 117; 170 clean events | Same experiment with the cache routine replaced; checkpoint118 still absent |

All five runs recover through the watchdog and restore the SRAM page. None
records kernel console text. QEMU counterparts reach their intended terminal
checkpoints, including118 for runs027/028. The VM-return probe removes the high
alias before the call, then validates the active table and empty slots before
reacquiring it at a terminal stop after return. Therefore absent118 also includes
possible failure in that cleanup/reacquisition; it does not identify a specific
instruction within the original memory initializer.

Ghidra MCP decompilation identifies `_thread_bootstrap`, `_cpu_init`,
`_processor_bootstrap`, `_PE_init_platform`, `_arm_vm_init` and `_pmap_bootstrap`.
The original VM initializer installs new page-table descriptors, invokes cache
maintenance, initializes pmap and sets up console facilities. Private captures
are retained under `work/native-xnu-arm-init-trace-005/`. Some ARM entry symbols
are not recognized by the imported analysis; instruction traces supply those
boundaries. Ghidra output is analysis evidence, not proof of physical execution.

## Cache-enabled replacement and negative result

The legacy whole-cache routine uses the same incomplete 32-byte set stride as
the entry loop, but is called here after new page-table writes with D-cache on.
The original `cache_enabled_a32.S` instead reads MIDR/CLIDR/CCSIDR, visits each
reported set and way, restores CSSELR and uses barriers. It preserves r1–r12,
LR and CPSR, masks interrupts temporarily, and makes no calls or ordinary memory
writes during maintenance. Unsupported geometry returns an error; the private
binding parks on that error instead of silently continuing.

Cross-build/disassembly and a standalone QEMU ABI probe pass. The probe checks
sentinel registers, LR and CPSR, but QEMU does not establish real dirty-cache
writeback. A private kernel run confirms execution through the replacement and
reaches118. Physical028 includes that exact replacement but still ends at117.
The initial entry cache loop is unchanged, making this a focused comparison.
The replacement has not fixed the physical stop; the phone has not yet supplied
an internal checkpoint proving the new cache function was reached.

## Camera recovery

Runs023/024 each contain 84 byte-identical JPEGs: respectively a Vimzo standby
placeholder and the dark phone. The user then noticed the stuck feed. Run026
has84 distinct frames and visibly shows the lit panel's diagnostic handoff text;
the user also reported seeing it. Run028 shows that text too. It is the original
handoff diagnostic, not an Apple logo, XNU's own verbose console or SpringBoard.

## Physical address review

The A64 manual section 3.1 (pages 73–75) places DRAM at `0x40000000`,
SRAM A1 at `0x10000`, MMC0 at `0x01c0f000`, MMC2 at `0x01c11000`,
UART0 at `0x01c28000`, and the GIC distributor/CPU windows at
`0x01c81000`/`0x01c82000`. The reviewed RAM layout uses the A1 page
`0x12000` for retained diagnostics, reserves the initializer below
`0x43000000`, scanout at `0x47c00000`, and the XNU arena at
`0x50000000..0x57400000`. The load validator rejects overlaps and FEL
readback verifies each uploaded chunk. Neither check proves that subsequent
kernel mappings or cache operations are correct.

Source: [Allwinner A64 User Manual, revision 1.1](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf).
The downloaded table extraction and rendered pages are retained privately
under `work/a64-memory-map-audit-001/`.

The [sunxi memory-map annotations](https://linux-sunxi.org/A64/Memory_map)
report a smaller usable SRAM C range than the manual suggests, ending at
`0x32fff`, with the following region reading as zero and ignoring writes.
Our current journal uses SRAM A1, outside that region. Earlier SRAM C
journal storage was abandoned after display-engine ownership interfered.
The `0xc0000000` kernel and temporary `0xc7f12000` diagnostic addresses are
virtual mappings, not A64 peripheral addresses. Correct physical placement
therefore does not resolve the remaining VM-initializer failure by itself.

## Guarded eMMC VM diagnostic, 25 September 2026

A private diagnostic of the same graphical XNU bundle completed the
`arm_vm_init` mapping loop in the partial QEMU machine and reached a bounded
checkpoint at the cache helper (stage 120). It deliberately stopped before
running that helper, so this is not a completed VM initialization or console
result. QEMU used the validated direct handoff initializer: its incomplete
PinePhone display model still prevents the physical NuttX initializer from
reaching XNU.

The diagnostic kernel and console module were staged temporarily on eMMC for
one guarded boot. The phone returned to Jumpdrive, but the next U-Boot and
Jumpdrive startup overwrote the SRAM A1 journal. Reading `0x12000` then
returned `0x00014003`, the same header observed in Jumpdrive before the run,
with no AHV1 record. Consequently this boot gives **no physical VM checkpoint**;
the return to Jumpdrive and the consumed one-shot marker only establish the
boot/recovery path. The original eMMC kernel and console module were restored
and their SHA-256 hashes verified. See
[the compact result](../validation/pinephone-emmc-vm-frontier.json).

The next physical VM test needs a checkpoint channel that survives the
recovery firmware's startup, or a live serial capture, before another staged
kernel experiment can distinguish a VM fault from a lost journal. QEMU board
fidelity remains a separate prerequisite for comparing the same initializer.

## Camera-visible VM checkpoint

A second private diagnostic used the existing 720 × 1440 scanout as that
channel. At the cache-helper call inside `arm_vm_init`, it mapped exactly the
first `0x40000` scanout bytes, painted opaque magenta, cleaned those cache
lines, and parked. It checks the boot arguments, TTBR1 and empty page-table
slots before writing. A bounded QEMU run reached stage 120 and verified every
painted byte and an untouched following page. Its direct QEMU handoff still
differs from the physical NuttX initializer.

The derived kernel and console module were read-back verified on eMMC for one
SD-selector native boot. Plain Jumpdrive `reboot` did not restart the phone;
`sync; reboot -f` did. The camera showed the loader text at 03:54:31 UTC,
then a solid bright strip with a magenta edge from 03:54:34 through 03:54:45.
The phone was sideways in the camera, so this vertical strip is the panel's
top ~91 rows. The strip was absent before the diagnostic and disappeared on
watchdog recovery. USB storage disconnected at the 03:54:26 sample and
returned at 03:54:57; the one-shot marker read back as `D`.

This unique visual marker is evidence that physical XNU reached the
cache-helper entry after the VM mapping loop and that its cleaned scanout
writes reached the live panel. The camera overexposed the magenta center to
white, so it cannot verify an exact physical pixel value. The diagnostic
parked before cache-helper return; pmap, console output, timer interrupts and
userspace remain unobserved in this boot. The original eMMC kernel and console
module were restored by hash, and all host partitions were unmounted. The
[compact record](../validation/pinephone-emmc-vm-visible.json) identifies the
private images, timestamps and restored hashes.

## Physical cache-helper return

A second terminal diagnostic kept the magenta entry marker and called the
linked `ahv_a53_clean_invalidate_all_enabled` replacement. It painted a
second `0x40000`-byte cyan band only if the helper returned zero, then parked
before pmap. Its bounded QEMU control reached stages 120 and 121, showed both
exact colors in RAM and left the following page untouched.

On the phone, the camera saw one bright strip with a magenta outer edge and
cyan inner edge from 04:01:36 through 04:01:46 UTC. The camera overexposed
the centers, but the continuous bright run across the same scanline expanded
from 59 pixels in the entry-only control to 115 pixels in this run. The
second band is written only after the replacement returns zero, so the
physical observation establishes that return and live post-return scanout
writes. It does not validate the old ARM1176 helper, the sufficiency of the
replacement's cache maintenance for XNU page tables, pmap setup, or console
output. The one-shot marker read back `D`; Jumpdrive returned; the original
kernel and console module were restored by hash and all host mounts removed.
[Compact evidence](../validation/pinephone-emmc-cache-return.json) identifies
the private QEMU and camera records.

## Original pmap return on the phone

The next private candidate resumes the original VM path after the linked A53
cache replacement. It leaves the original BL to `_pmap_bootstrap` intact and
replaces only the following BL to `_printf_init` with a terminal branch. That
terminal validates the live TTBR1, TTBCR and an empty high L1 slot, maps the
reserved scanout through the current tables, paints the first `0x80000` bytes
opaque green and parks. A QEMU control confirms the pmap call and return,
the terminal branch, exact green pixels and an untouched following page.

On the phone, the loader text was followed by a bright green-edged band from
04:09:36 through 04:09:46 UTC in the sideways camera view. The first-frame
SHA-256 and private observation index are in the
[compact evidence](../validation/pinephone-emmc-post-pmap.json). This visible
marker establishes that the physical `_pmap_bootstrap` returned, the live
table checks passed and the new terminal mapping reached the panel. Camera
exposure saturated the band center; it does not prove exact pixel values.
The diagnostic stops before `_printf_init`, console creation, timer delivery
or userspace. Jumpdrive recovered, the marker read back `D`, the original
eMMC kernel and console module were restored by hash, and all host mounts
were removed.

## Original XNU console diagnostics: QEMU success, physical boundary

A private terminal candidate retained the original `_pmap_bootstrap` and
`_printf_init` calls. It changed the kernel serial-console table entry to a
bounded wrapper that forwards each character to the original UART callback,
buffers the first line, and, on newline, maps the reserved physical scanout
through the live post-pmap page table and renders those buffered characters.
The renderer then parks. Its QEMU control captured 111 bytes matching the
original UART output byte for byte: the first `Darwin Kernel Version 9.0.0d1`
line. The QEMU screenshot contains three wrapped lines of text; it is a
control for this terminal diagnostic, not a continuing boot.

In one guarded PinePhone boot, the camera showed the loader handoff text at
04:17:24 UTC. Later frames showed overexposed white rows on the same navy
background. They initially looked like new console output. A second guarded
test used a smaller, dimmer four-line wrapper that passed a separate QEMU
control: 237 captured bytes exactly matched four original UART lines. Its
physical frame at 04:26:55 UTC clearly reads the *loader's* two lines,
`AARCH32 KERNEL HANDOFF` and `ENTERING XNU`; the next frame has the same
two-row shape, merely saturated by the camera. Neither physical run therefore
establishes that XNU's first serial callback ran. The physical console
frontier remains after the green post-pmap marker. The serial callback calls
the staged A64 `_uart_putc` body through virtual `0xe0000014` / `0xe0000000`.
Whether that mapping and the UART status loop work after physical pmap return
requires a distinct diagnostic.

Both guarded attempts returned to Jumpdrive, the one-shot selector read back
`D`, and the original eMMC kernel and console module were restored by SHA-256
with all host partitions unmounted. The [first-line record](../validation/pinephone-emmc-first-console-line.json)
and [four-line record](../validation/pinephone-emmc-four-console-lines.json)
keep the QEMU controls and physical negative observations separate. They
motivated distinct visual markers around the first serial callback, so later
camera frames could not be confused with loader text.

## Physical return from `_printf_init`

A third private diagnostic kept the original call to `_printf_init` and
replaced only the following branch with an ABI-preserving hook. That hook
paints a purple 16-row band at portrait rows 96–111, then executes the
displaced original branch. A separate serial-table hook paints an orange band
at rows 128–143 immediately on callback entry, before any UART write. If it
captures a full line, it draws that line in dim text and parks. Its bounded
QEMU control reached both hooks and captured the exact 111-byte Darwin line
without calling the staged UART writer. The two bands are separated in the
QEMU framebuffer, so the phone test can distinguish these boundaries.

On the PinePhone, camera frame 18 showed no marker; frames 19–25 showed one
new, narrow bright stripe around image x=510–525, at the expected sideways
position of the purple band. The center is overexposed, so its exact purple
pixel values cannot be read. The separate orange-position band and dim
Darwin text were not observed. This supports return from physical
`_printf_init` and a successful post-pmap scanout write. It does **not**
establish serial callback entry. The next measured interval is the original
branch at `c005b150` and subsequent console setup before the first callback;
the staged A64 UART loop is still untested on the phone.

USB export disappeared at sample 10 and returned at sample 41 after the
guarded boot. The SD selector read back `D`; the original eMMC kernel and
console module were restored and hash checked; all host partitions were
unmounted. The [compact result](../validation/pinephone-emmc-printf-return.json)
links the private QEMU and camera records.

## Physical return from `_panic_init`

The next private terminal diagnostic kept the purple `_printf_init` return
marker, executed the displaced original call to `_panic_init` at `c0019768`,
and painted a separated yellow 16-row band at portrait rows 176–191 only if
that call returned. It then parked before `_PE_init_kprintf`. QEMU showed the
two exact bands with no callback, UART output or exception. The yellow band
was moved away from the loader text before the phone run.

The PinePhone camera captured both bands separately, including a visibly
yellow stripe, from 04:43:41 through 04:43:48 UTC. This establishes return
from the physical original `_panic_init` call along the staged path. The
diagnostic deliberately stopped before `_PE_init_kprintf`; it says nothing
yet about serial initialization or the first Darwin line. USB export returned
at sample 40, the selector read back `D`, and the original eMMC files were
restored by hash with all partitions unmounted. The [compact result](../validation/pinephone-emmc-panic-return.json)
records the private control and camera hashes. The next checkpoint belongs
around `_PE_init_kprintf`, which calls the staged serial initializer.

## Physical entry to `_PE_init_kprintf`

A private terminal diagnostic retained the post-`_printf_init` purple marker
and original `_panic_init` call. It replaced the following branch at
`c005b156` with a hook that paints cyan at portrait rows 224–239 before
calling the original `_PE_init_kprintf(0)`, paints red at rows 272–287 only
after its return, and then parks. The bounded QEMU control displayed all
three bands, executed the original call, recorded no exception, and left
the input hashes unchanged. The physical and QEMU boot initializers still
differ.

The first Telnet command was disconnected too soon: USB export stayed up,
the selector remained `N`, and the camera showed Jumpdrive's charging
graphic. The repeated command remained connected until the shell echoed
`sync; reboot -f`; USB then disconnected. During that guarded native boot,
camera frames 18–25 showed the purple and cyan bands at their separate
sideways positions, but no red band. Thus physical XNU reached the call to
original `_PE_init_kprintf`; this observation does not establish its return.
The next diagnostic must bracket its `_serial_init` path or first UART
driver initialization to locate the stop. The camera saturates the band
centers, so their exact RGB values are established only in the QEMU control.

Jumpdrive USB returned at sample 40; the selector read back `D`. The
original eMMC kernel and console module were restored by SHA-256, and the
host unmounted both staging volumes. [Compact evidence](../validation/pinephone-emmc-pe-kprintf-entry.json)
identifies the private QEMU and physical observations. No original physical
XNU verbose text, root filesystem mount or user interface was observed.

## Physical entry to `_serial_init`

The next private probe replaced the original Thumb BLX from
`_PE_init_kprintf` at `c01605de` to ARM `_serial_init` at `c01609cc` with a
bounded wrapper. It kept the purple and cyan markers, painted lime at
portrait rows 304–319 before the original `_serial_init` call, painted blue
at rows 336–351 only after its return, and parked. QEMU showed all four
distinct bands, executed the original routine, recorded no exception and
left the loaded inputs unchanged. This control uses a different boot
initializer from the physical phone.

In one guarded phone boot, frames 19–24 visibly showed the purple, cyan and
lime stripes, with no separate blue stripe. The sideways camera view and
overexposure prevent an exact RGB assertion, but the lime position is
distinct from the previous bands and loader text. Thus physical XNU reached
the original `_serial_init` call; its return was not observed. The next
boundary is inside that routine, particularly its UART mapping and driver
initialization. USB export returned by sample 40, the selector read `D`,
and the original eMMC files were restored by hash with staging volumes
unmounted. [Compact evidence](../validation/pinephone-emmc-serial-init-entry.json)
records the private report and frame hashes. No original XNU verbose line
is yet established on the phone.

## Physical UART `_ml_io_map` entry

The next private terminal probe kept the purple, cyan and lime markers,
then wrapped the original BLX at `c0160af4` inside `_serial_init`. The
wrapper painted magenta at portrait rows 144–159 before calling original
`_ml_io_map` with its original UART physical address and length, painted
yellow at rows 176–191 only after that call returned, and parked. In QEMU,
both added bands appeared, original `_ml_io_map` ran and installed the
expected UART L2 PTE, and no guest exception or input mutation occurred.

The physical camera captured a distinct magenta-position stripe along with
the earlier purple, cyan and lime stripes in frames 21–25. A separate
yellow-position stripe did not appear before watchdog recovery. This
supports physical entry to the original `_ml_io_map` call, while its return
remains unobserved. It narrows the console stop to that mapping path or the
wrapper's post-call marker; a finer checkpoint inside the mapping routine
is the next acceptance test. The camera overexposes the band centers, so
exact RGB values are verified only in QEMU. Jumpdrive returned by USB sample
40, the selector read back `D`, and the original eMMC files were restored
by hash with both staging volumes unmounted. The [compact result](../validation/pinephone-emmc-uart-map-entry.json)
keeps the private QEMU and physical records separate.

## Physical early `_pmap_map_bd` entry

Ghidra shows `_ml_io_map` delegates to `_io_map`. The latter calls
`_pmap_map_bd` while the global `_kernel_map` is zero; otherwise it
allocates pageable kernel virtual space and calls `_pmap_map`. A private
diagnostic marked entry to `_io_map` (teal), entry to the early
`_pmap_map_bd` branch (green) or heap branch (red), and return from the
selected subcall (blue). The terminal probe retained the earlier purple,
magenta, cyan and lime markers. Its QEMU control found `_kernel_map=0`,
showed teal, green and blue, and confirmed original `_pmap_map_bd` returned
without an exception. The branch markers were spaced apart for the camera.

On the phone, frame 24 showed the teal and green stripes at their expected
separate sideways positions, together with the earlier markers. Neither
the heap red stripe nor the blue subcall-return stripe appeared through
frame 26. This supports the same early branch and entry to original
`_pmap_map_bd` on the phone, but not its return. The next check belongs
inside its PTE lookup/write and cache/TLB maintenance path. The camera
overexposes band centers, so exact colors are established by QEMU only.
USB export returned at sample 40, the selector read back `D`, and the
original eMMC kernel and console module were restored by SHA-256 with both
staging volumes unmounted. [Compact evidence](../validation/pinephone-emmc-pmap-map-bd-entry.json)
records the private control and physical frames.

## Physical stop in `_clean_mmu_dcache_region`

The next private terminal probe repainted only the checked first 352
portrait scanout rows and then drew separate 16-row bands as original
`_pmap_map_bd` advanced. It marked entry, PTE lookup entry/return, PTE
store, `_clean_mmu_dcache_region` entry/return, and TLB flush entry/return.
The QEMU control showed all nine bands, including the final parent-call
return, with original lookup, cache and TLB routines executing and no
guest exception. The physical NuttX initializer still differs from this
QEMU direct handoff.

On the PinePhone, frame 23 showed five spaced bands, through the red band
painted immediately before the original cache-clean call. The blue band
painted after its return and the later TLB bands were absent through frame
25. This localizes the observed physical nonreturn to
`_clean_mmu_dcache_region` or the immediately following return marker.
The original routine uses ARM1176-era CP15 line-clean instructions with a
32-byte step. A Cortex-A53-compatible implementation needs a separate
bounded control and phone validation; the band alone does not identify
which instruction inside the original routine stops. Camera exposure again
prevents exact physical RGB checks. USB export returned by sample 49, the
selector read `D`, and original eMMC files were restored by hash with
staging volumes unmounted. [Compact evidence](../validation/pinephone-emmc-cache-region-entry.json)
identifies the private control and camera frames.

## A53 cache-line replacement returns on the phone

A private derived module kept the same terminal progress markers but
redirected the `_pmap_map_bd` cache-clean call to a new AArch32 A53 helper.
It checks MIDR and CTR, uses the measured 64-byte D-cache line size, rounds
the requested virtual range to those lines, performs DCCMVAC for each line,
and brackets the operation with DSB SY. Unsupported CPU or geometry parks
in the bounded diagnostic. The QEMU control ran the replacement, did not
execute the original 32-byte-step helper, and showed all nine progress
bands including the TLB and parent-call returns, with no guest exception.

On the PinePhone, camera frame 24 showed nine separate bands, including the
blue cache-clean return at portrait rows 176–191, magenta/cyan TLB entry
and return at 208–255, and the final blue `_pmap_map_bd` return at 336–351.
This establishes that the replacement allowed the measured UART page-map
path to complete on physical hardware. The terminal probe parks before
`_ml_io_map` can return, so it does not yet prove serial setup or original
verbose output. The exact original cache-clean instruction that failed
was not identified; HCR_EL2.TPC on the phone remains unmeasured. The
camera saturated band centers, so exact RGB values are QEMU evidence only.

Jumpdrive returned by sample 49 and the selector read `D`. During
restoration, an assertion stopped after the original kernel file had been
restored but before the original console module was restored. A second
hash-checked operation restored the console module; both final eMMC files
match their original SHA-256 values, and the host unmounted the staging
volumes. [Compact evidence](../validation/pinephone-emmc-a53-range-clean-return.json)
links the private QEMU and camera records. The next physical test should
retain this A53 helper while allowing the original `_ml_io_map`,
`_serial_init` and `_PE_init_kprintf` calls to continue.

## Serial and console entry return on the phone

A second private candidate retained the A53 range-clean binding at the
measured UART `_pmap_map_bd` callsite and resumed the original outer calls.
Its QEMU control showed `_ml_io_map`, `_serial_init` and
`_PE_init_kprintf` returning. It captured the original 111-byte Darwin
kernel version line from XNU's serial-table callback and rendered it to
the test scanout. The QEMU initializer still differs from the physical
bundle, so this is a control rather than physical console evidence.

The guarded physical run showed five spaced progress bands: the mapping,
`_ml_io_map`, serial and PE returns, then an orange band painted on entry
to the original serial callback. The camera did not show a complete Darwin
line before Jumpdrive returned. Thus physical XNU reached its real console
callback, but the callback's later characters and renderer remain unverified.
The callback paints its entry band before buffering its first character;
camera frames cannot locate the subsequent stop. A later original cache
helper call, another MMIO access, or a rendering issue remains possible.

The one-shot selector read `D` after reboot. The derived eMMC kernel and
console module matched their staged SHA-256 values; both original files
were then restored and verified by SHA-256, and all host partitions were
unmounted. [Compact evidence](../validation/pinephone-emmc-console-callback-entry.json)
identifies the private QEMU report and physical frame. The next diagnostic
should display each original callback character as it arrives so a partial
line gives a bounded, visible progress measure.

## Original console characters reach the physical panel

The next private candidate kept the same XNU callsite binding and changed
the callback diagnostic to render each received character immediately.
A gray band advances four framebuffer pixels for each character. QEMU
captured all 111 original bytes through newline, rendered the complete
Darwin line, and measured exactly 7,104 gray pixels (111 × 4 × 16), along
with all five call-path bands. The original callback bytes were unchanged.

On the phone, the five return/entry bands appeared again. A gray progress
band became visible and was stationary in camera frames 25–35. Its measured
height in the sideways camera image is about 78 pixels; scaling from the
roughly 440-pixel camera height of the 720-pixel panel suggests about 32
characters. This is an estimate, not a readback of XNU's counter. The
complete Darwin line was not visible before guarded Jumpdrive return.
The partial band establishes physical callback progress beyond entry but
does not distinguish a stalled callback, a later platform dependency, or
display visibility of subsequent writes. [Compact evidence](../validation/pinephone-emmc-console-byte-progress.json)
pins the private control and camera frames. The selector returned to `D`,
both original eMMC boot files were restored by hash, and all host volumes
were unmounted. A QEMU trace around this approximate character count is
the next diagnostic.

## Callback return checkpoints do not yet resolve the physical stop

The original QEMU formatter calls the serial callback once per character;
the trace shows no special 32-byte buffer transition. A private wrapper
therefore painted full-width bands only after the callback returned at
counts 32, 64 and 96. QEMU captured the exact 111-byte line, counted 110
returns before the newline callback parked, and showed all three bands.

The guarded phone run again showed the earlier five call-path bands and
the short gray per-byte band, but none of the three new return bands.
This is consistent with fewer than 32 callback returns. It is also
consistent with later framebuffer writes remaining invisible to display
scanout; the private section's effective memory type and write visibility
were not independently measured. The small gray band alone is not an exact
counter readback. Jumpdrive returned, the selector was `D`, and both
original eMMC boot files were restored by hash before all host partitions
were unmounted. [Compact evidence](../validation/pinephone-emmc-console-return-checkpoints.json)
pins the private control and camera frame. The next useful discriminator
is a debug readback of the counter or a measured scanout coherency probe,
not an assumed 32-byte formatter fix.

## Physical scanout class is Device or Strongly Ordered

The next private probe read SCTLR, PRRR and NMRR at the first serial
callback. For its measured section descriptor (`TEX/C/B=000`), the
Cortex-A53 translation rules classify the mapping as Strongly Ordered when
SCTLR.TRE is clear, or use PRRR.TR0 when TRE is set. It painted a blue
full-width band for either non-Normal class and a pink band for Normal
memory. Only Normal would invoke the verified A53 VA-to-PoC clean on the
small scanout updates. Reserved classification failed closed.

QEMU read SCTLR `0x30d0380d`, PRRR/NMRR zero, classified Device nGnRnE,
captured the full 111-byte line and all return checkpoints. The physical
camera showed the blue class band, the same short gray byte-progress bar,
and no return-32 band. This establishes the physical class as Device or
Strongly Ordered under the source-backed classification; it does not
distinguish those two classes or give their raw CP15 values. The Normal
cache-clean branch was not taken on this phone run. An invisible dirty
Normal-cache-line explanation for the absent return band is therefore
unlikely, although camera visibility remains a practical limit. The
original eMMC files were restored by hash after guarded Jumpdrive return.
[Compact evidence](../validation/pinephone-emmc-console-memory-class.json)
links the private control and camera frame. The next diagnostic removes
per-character framebuffer drawing to see whether the instrumentation
itself causes the partial first line.

## Minimal callback still stops before a complete first line

A private control returned to the original callback shape: buffer each
byte, paint only broad entry-count bands at 16, 31, 32, 64 and 96, and
render the whole line only on newline. There was no per-character font or
gray-bar work and no extra post-return wrapper. QEMU reached all five
bands and the exact 111-byte Darwin line. On the phone, the 16-entry band
appeared, but the 31/32/64/96 bands and full line did not. Thus at least
16 original callback entries occurred, and removing per-character drawing
did not resolve the incomplete physical line. The 16-entry band's own
full-width paint may also have caused delay or nonreturn, so the missing
later bands do not establish a precise character cutoff. The guarded
selector returned to Jumpdrive; both original eMMC files were restored
by hash and all host partitions unmounted. [Compact evidence](../validation/pinephone-emmc-console-minimal-count.json)
pins this comparison. The next test should run the same bounded drawing
code on a synthetic in-kernel character source, independently of XNU's
formatter, before attributing the stop to either code path.

## Physical A53 renders a complete 111-byte synthetic line

A private control used the already proven PE-return hook to feed 111
synthetic ASCII bytes through the same assembly callback and per-byte C
framebuffer renderer, then parked on newline before XNU's original Darwin
print. QEMU captured the exact synthetic line and the complete 7,104-pixel
gray progress bar. The physical camera showed the complete two-row text
shape and a full-height bar corresponding to all 111 bytes. Camera
overexposure prevents exact text-byte verification on the phone, but the
bar length and terminal layout clearly differ from the partial original
Darwin runs. This proves that the A53, callback wrapper, framebuffer
mapping and panel can carry a full line in this early boot context.

It does not prove the original XNU formatter or caller can do so: that
path was deliberately not invoked in this control. The original printer
may depend on a different stack, memory access, locking or exception path.
The guarded selector returned to Jumpdrive, both original eMMC boot files
were restored by SHA-256, and host partitions were unmounted. [Compact
evidence](../validation/pinephone-emmc-synthetic-console-line.json) binds
the QEMU report and camera frame. Next work should compare the original
formatter/caller path directly and make a source-backed compatibility
change; the synthetic renderer is a diagnostic, not an OS boot result.

## Original kernel log sink is not the sole first-line blocker

Disassembly of the original `_conslog_putc` path shows a second sink after
the serial callback: `_log_putc` acquires a lock and appends the character
to an in-memory kernel log. The successful synthetic control had called
the serial callback directly and bypassed this sink. A bounded private
control replaced only the asserted Thumb BL to `_log_putc` with `nop.w`.
The original Darwin format string, formatter, serial dispatch and callback
were retained. This is a diagnostic omission of kernel logging, not a
proposed runtime change.

QEMU confirmed the BL was skipped, `_conslog_putc` still ran, and its
original 111-byte Darwin line reached the same serial renderer. The
physical phone still showed the short partial original-line progress bar
without a complete line. The USB export returned at observation sample
32, the SD selector was `D`, and the original eMMC kernel and console
module were restored by hash. The secondary kernel log sink is therefore
not sufficient to explain the physical stop. The remaining formatter,
`_cnputc` dispatch and asynchronous execution paths still need isolation.
[Compact evidence](../validation/pinephone-emmc-log-sink-isolation.json)
records the controlled comparison and restoration.

## Direct serial dispatch also leaves the physical stop

The next private control retained the original `%s\n` Darwin print and
formatter but replaced `_conslog_putc`'s `_cnputc` BL with a short adapter
to the same tested console-table callback. It retained the preceding
control's `_log_putc` skip, so the two paths were isolated together.
QEMU verified both exact instruction substitutions and captured all 111
original Darwin bytes through newline with the complete progress bar.

On the phone, the same short original-line bar appeared without the full
line. Jumpdrive returned at observation sample 32, its selector was `D`,
and the original kernel and console module were restored by SHA-256 before
all host partitions were unmounted. This rules out the original serial
dispatch and log append **together** as necessary causes of this measured
stop. It does not validate either bypass as a boot fix. The next diagnostic
should isolate the source string or original `_printf` caller/formatter
state from a timed physical interruption. [Compact evidence](../validation/pinephone-emmc-console-dispatch-isolation.json)
pins the comparison.

## Moving the Darwin string leaves the same physical stop

A further private control changed only the original `%s` pointer literal
to a mapped module copy of the same 110-byte Darwin string plus NUL. It
retained the original caller and formatter and the preceding direct
dispatch/log-sink controls. The stage builder asserted that no other
kernel or module bytes changed relative to the previous control. QEMU
read back the copied bytes and captured the exact original 111-byte
line including newline.

The phone again showed only the short partial progress bar. Jumpdrive
returned at sample 32, the selector was `D`, and the original eMMC
files were restored by hash before unmounting every exported partition.
The original source VA is therefore not sufficient to explain the stop.
The next useful experiment needs execution-state evidence at the physical
frontier: a fault/IRQ indicator or bounded original-call progress
checkpoint. More display or source-pointer substitutions would repeat
the same uncertainty. [Compact evidence](../validation/pinephone-emmc-console-source-alias.json)
records the comparison.

## Physical first print enters the undefined-instruction vector

The next private diagnostic changed four asserted original XNU vector
literals for undefined instruction, prefetch abort, data abort and IRQ.
Each points to a terminal AArch32 snapshot stub in unused mapped module
memory. The stub records banked LR/SPSR, fault registers and callback
count, then paints a class band and two binary strips on the established
scanout alias. A separate QEMU-only bad-pointer control entered the real
data-abort vector, recorded `DFSR=5`, `DFAR=deadbeef` and the expected
faulting formatter byte load, and validated every scanout bit cell. The
normal QEMU control printed all 111 original bytes without entering the
stub. Only the normal artifact was staged on the phone.

The phone showed a new strip by camera frame 10 and retained it through
frame 20. That first capture proved vector entry, but its close color and
bit lanes could not identify the class. Jumpdrive returned, the selector
was `D`, and the original eMMC files were restored by hash.
[The first compact record](../validation/pinephone-emmc-firstprint-exception-vector.json)
preserves that narrower result.

A second private probe separated the four class bands by 64 guest rows,
cleared the first 352 scanout rows, and put raw exception LR and detail bits
in separate lanes. QEMU printed all 111 original bytes with no exception;
synthetic data-abort and forced class-layout controls verified the bands
and bit cells. On the phone, only the undefined-instruction band at row 32
appeared. Eleven consecutive camera frames independently decode the raw
`LR_und` candidate as `0xc00e33fc`. The class identification is strong;
the LR is camera-derived rather than a direct register read. A third probe
reused the second lane for saved SPSR, with a true QEMU Thumb undefined
instruction as a control. The physical frames decode `SPSR=0x800003f3`
across all eleven frames. Its T bit is set and its saved mode is SVC, so
the candidate fault address is `LR_und-2 = 0xc00e33fa`. The original
bytes there are in an inline HFS B-tree data island, not the intended
first-print instruction stream. This suggests an unintended control-flow
transfer; it does not prove what corrupted the branch or whether our
diagnostic callback contributed.

A fourth terminal probe read the interrupted SVC bank's LR without using
the exception stack. Its QEMU Thumb-undefined control passed. The phone
again captured the same class and `LR_und`; the second lane decodes the
SVC LR candidate as `0xc03e7bf4`. That address lies in original ARM code,
but a saved SVC LR can be stale after earlier calls and is not, by itself,
the source of the bad branch. All three spatial runs returned to Jumpdrive
at sample 32 or 33. The `D` selector and baseline kernel/module hashes
were verified after each run, and all USB-exported partitions were
unmounted. [The follow-up evidence](../validation/pinephone-emmc-firstprint-undefined.json)
pins the QEMU controls, private frame reports, register decoding method
and restoration checks.

## Print-path isolation keeps the same physical exception

Three more private controls kept the same terminal exception recorder and
changed the first-print path cumulatively. Stage 006 replaced the
diagnostic character-rendering entry with `bx lr`. Stage 007 also restored
the original XNU console-dispatch BL while retaining a no-op callback.
Stage 008 additionally restored the original kernel-log BL and Darwin
string pointer. All three normal QEMU variants passed the measured early
checkpoint; separate synthetic data-abort and true Thumb-undefined
variants verified the exception recorder. The QEMU normal variants later
parked on an IRQ because the recorder intentionally intercepts it, so
those runs do not establish continued startup.

All three phone runs still painted only the undefined-instruction band.
Their frames 10–20 decode the same raw `LR_und=0xc00e33fc` and candidate
SVC LR `0xc03e7bf4` as the preceding capture. Each one-shot attempt
returned to Jumpdrive at sample 32; selector `D`, original kernel and
module hashes, and host unmounts were checked. The renderer, direct
console-dispatch shortcut, log-sink bypass and copied source pointer are
therefore not sufficient causes of this physical fault. The result does
not establish that the callback mechanism, other boot hooks, or physical
memory/cache state are sound. [The isolation record](../validation/pinephone-emmc-firstprint-isolation.json)
pins each build, QEMU control, frame decode and restoration. The next
work should trace the bad branch or stack state with the least possible
instrumentation; changing an unrelated A64 driver would not follow from
the measured exception.

## Kernel word boundary through `_printf_init`

Seven additional private stages retained the terminal exception recorder and
used QEMU normal, data-abort and true Thumb-undefined controls before a
guarded phone boot. The first paired phone capture reads the aligned word at
the candidate fault site as `0xee0f7fba` while `LR_und` again decodes as
`0xc00e33fc`. A separate L1-entry capture retains the `0x50000000` physical
section base, but one low descriptor bit cannot be resolved from the camera.

The next stages sample the same word at physical first entry, just before
`arm_vm_init`, immediately after pmap and immediately after `_printf_init`
returns. Eleven frames per stage consistently decode `0xffff8061` at those
earlier boundaries, versus `0xee0f7fba` in the fault handler. The staged
kernel file contains `0xffff8021` at the corresponding offset. That one-bit
early discrepancy may be an optical decoding error; it is not a verified
DRAM failure. The large change is visible in the later exception, but an
overwrite, translation error, cache issue and diagnostic interaction remain
unresolved. Ghidra confirms `_printf_init` initializes locks and the BSD log.
Later guarded runs, described below, establish a boundary after all of
`arm_vm_init`, superseding the earlier proposed console/serial checkpoint.

All seven phone attempts returned to Jumpdrive at sample 32 or 33. After
each one, the SD selector read `D`, the baseline eMMC kernel and console
module hashes matched, and the USB-exported partitions were unmounted.
[The compact boundary record](../validation/pinephone-emmc-firstprint-word-boundary.json)
pins private builds, QEMU controls, camera frames and restoration. The
[active milestone](77-physical-first-verbose-milestone.md) defines the next
acceptance test: a complete original Darwin line on the phone.

## Physical return from `arm_vm_init`

Further private controls retained the original renderer and serial/log
dispatch. Normal QEMU runs captured the exact 111-byte original Darwin line;
forced data-abort and true Thumb-undefined controls verified the terminal
exception display. On the phone, inserting local TLB invalidation after
`_printf_init`, at callback entry and at the measured pmap PTE-update boundary
did not produce the complete line. In the callback-entry variant the camera
read zero callback entries. A shim at the first original Darwin `_printf`
call was not reached in its physical variant. These are candidate-specific
measurements; earlier per-character display bands alone did not prove that
the original Darwin line was being rendered.

A later probe marked entry and return from six original `arm_vm_init` setup
calls. Its physical phase lane decodes `0x61` in all eleven steady frames,
the value written after `_PE_init_printf` returns. The next probe placed an
ARM-state marker at `c01a28d4`, immediately after the BLX to `arm_vm_init`
returns to `arm_init`. It writes `0x70` and `~0x70` to separate module words.
The terminal vector shows the first word again after local TLB invalidation.
All eleven steady phone frames decode `0x70`, `0xffffff8f`, `0x70` using the
calibrated camera projection, with a minimum threshold margin of 37. Thus
the phone executes the original VM initializer's return path and reaches the
next ARM instruction. The physical stop is later, before the first Darwin
print in the current candidate. It is not yet tied to a specific later call.

The earlier linear camera projection read `0xee0f7fba` and `0xffff8061` for
the candidate fault word before and after TLB invalidation. The calibrated
projection changes those exact values, with some borderline bits in the
post-invalidation word. The reliable observation is the *difference* across
the local invalidation, not those exact earlier hex words. The root cause
cannot yet be named from a camera-derived code word. The redundant return
marker has a much wider optical margin and exact complement agreement.

All guarded attempts returned to Jumpdrive at observation sample 32. The SD
selector read `D`, the baseline eMMC kernel and console module were restored
by SHA-256, and all exported host partitions were unmounted. The
[new frontier record](../validation/pinephone-emmc-postvm-frontier.json)
pins the private artifacts, QEMU controls, camera decoder and restoration.
The next diagnostic belongs in the original ARM startup between the
`arm_vm_init` return and `_kernel_bootstrap`, where the first Darwin line
would be printed.

## Corrected CP15 barrier boundary and continuing test

The calibrated camera decoder invalidated the earlier inferred Thumb/HFS
site. Eleven archived steady physical frames instead decode ARM state,
`LR_und=0xc00611dc`, `SPSR=0x800001d3`, so the fault PC is `c00611d8`.
The original word there is `0xee073f9a`, a legacy CP15 DSB encoding. A
dynamic fault-word capture independently reads that word on the phone. QEMU
measured `SCTLR` before/after original VM setup as `0x30d0380d` and, with a
one-bit compatibility hook, `0x30d0382d`. The physical one-bit run displayed
original Darwin verbose text and progress bars. The first-line QEMU receipt
is 111 bytes with FNV-1a hash `0x4c29150f`; saturated camera text does not
support an exact physical byte claim.

A further continuing candidate returns from the console callback and tail
calls the original allocator instead of stopping at a diagnostic heap hook.
Its direct-handoff QEMU run reaches a later data abort, `DFAR=0x40000054`.
The equal-size physical boot script omitted watchdog register writes. The
phone remained on static verbose text/bands without Jumpdrive reappearing
during 90 seconds; the user then manually rebooted it. The SD one-shot
selector had already reset to Jumpdrive recovery `D`. No physical root mount
or original userspace checkpoint has been observed. The next test is a
bounded later-fault trace in QEMU, then a matching physical trace when the
phone is available. [Current evidence](../validation/pinephone-native-continuing-2026-09-25.json).
