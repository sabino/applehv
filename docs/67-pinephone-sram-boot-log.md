# 67. PinePhone SRAM breadcrumbs for direct-FEL boot

## Why this path

The direct-FEL NuttX LCD diagnostic reset through the one-second watchdog and
returned to the SD FEL stub, but produced no visible LCD image before recovery.
The immediate need is a boot-stage/error record that can be fetched over FEL
after reset, before another SPL run initializes DRAM. UART0 is a separate
board-level serial signal; the PinePhone USB-C connection and BootROM FEL do
not automatically bridge UART0 to the host. The tested LCD configuration has
`CONFIG_RAMLOG=y`, but `CONFIG_RAMLOG_SYSLOG` is disabled; that DRAM-backed
buffer is not read by the post-reset FEL path. Its USB device stack is disabled,
and this build has no A64 USB-device-controller backend, so USB CDC logging
would be a separate driver task.

## Address and access facts

The A64 User Manual V1.1 lists SRAM A1 at `0x10000..0x17fff` and SRAM C at
`0x18000..0x3ffff` (160 KiB). The [upstream Linux A64 device tree](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi)
describes SRAM C as `reg = <0x18000 0x28000>` and tags it
`allwinner,sun50i-a64-sram-c`. The [linux-sunxi experimental memory map](https://linux-sunxi.org/A64/Memory_map)
notes a narrower observed CPU-readable/writable range ending at `0x32fff`,
with `0x33000..0x3ffff` reported as read-as-zero/write-ignored. The earlier
candidate page `0x28000..0x28fff` is inside both the manual's range and that
narrower observed range. The Linux community map is experimental evidence,
not a vendor guarantee.

The returning SPL and the existing 112-byte FEL probe execute in SRAM A1 at
`0x10000`; the historical journal page at `0x28000` did not overlap that load
area. SRAM C ownership is changed later by DE initialization, so the current
journal uses the retained SRAM A1 page at `0x12000` (see below). In
the pinned NuttX source, `arch/arm64/include/a64/chip.h` maps `0..0x1fffffff`
as the Device region, and `arch/arm64/src/a64/a64_boot.c` applies
`MT_DEVICE_NGNRNE | MT_RW | MT_SECURE`. Thus `0x28000` is already identity
mapped after NuttX enables the MMU, with an uncached, ordered Device mapping.
The direct-FEL image's configured DRAM starts at `0x40000000`; its entry is
`0x40080000`. No SRAM translation-table change is needed for this page in the
current NuttX configuration.

The Allwinner manual defines watchdog configuration value `1` as a reset “to
whole system.” It does not promise SRAM C retention across that reset. The
physical test below established retention for the tested `0x28000` page and
watchdog/FEL route only.

## Physical retention test

On PinePhone v1.2a, a bounded test saved the existing 4096 bytes at
`0x28000`, wrote a pattern, verified it before reset, armed the one-second
whole-system watchdog, and waited for the same SD FEL stub to return. The host
then read the same page at the new FEL device identity before running SPL or
initializing DRAM. The pre-reset and post-reset page hashes match
(`a9f5a3ab3104bfeb126b1beb2d49d1e236b5f840689c62f12e938796e6e37e53`). The
original bytes were written back and verified
(`db74f31678342e9b2cc036a9859451c0ed654db56eae1d6e93c1505b229416db`).
The report records `retained: true`, `restored: true`, and
`storage_writes: false`; no SD or eMMC contents were written.

Evidence is in ignored
`work/pinephone-sram-retention-001/report.json`, with the before/after and
restored binary captures in that same directory. This is one successful
watchdog-reset/FEL-stub route on this board. It does not establish retention
after cold reset, power removal, other reset sources, a different firmware
path, or every SRAM C address. Do not treat the whole SRAM C region as a
general-purpose persistent store.

## Breadcrumb journal format

The experimental journal occupies exactly 4096 bytes; all fields are
little-endian 32-bit words and contain no pointers. Earlier runs placed it at
physical `0x28000`; the current implementation moves the same format to
`0x12000` in SRAM A1. This format description does not imply that every field
has been exercised on hardware.

| Offset | Word(s) | Meaning |
| --- | --- | --- |
| `0x00` | 0 | Magic `0x31564841` (`AHV1` bytes) |
| `0x04` | 1 | Format version `1` |
| `0x08` | 2 | Ring capacity `508` records |
| `0x0c` | 3 | `next_seq`, published record count |
| `0x10` | 4 | Informational wrap count; may lag if watchdog fires during update |
| `0x14` | 5 | Latest stage code |
| `0x18` | 6 | Reserved, zero |
| `0x1c` | 7 | Header size `32` bytes |
| `0x20` | 8 onward | 508 records of 8 bytes each |

Each record is `{event_word, commit}`. `event_word` stores the event kind in
its high 8 bits and a 24-bit payload in its low bits: kind 1 is a stage, kind
2 a console byte, and kind 3 a signed 24-bit status value (sign-extend when
decoding). A producer clears the
record's commit word, writes the event word, executes a data-memory barrier,
writes `commit = sequence + 1`, executes another barrier, then publishes
`next_seq = sequence + 1`; a stage event also updates `latest_stage`. The ring
slot is `sequence % 508`. A decoder should accept only sequence numbers in
`[max(0, next_seq - 508), next_seq)` whose commit equals `sequence + 1` and
should mark missing or partial slots explicitly. These fields make a record
interrupted by reset distinguishable from a committed event.

For earlier SRAM C runs, after the watchdog's FEL return the host requested
`sunxi-fel read 0x28000 4096 <capture>` before DRAM reinitialization. The
current A1 journal uses the same sequence with address `0x12000`; read it
before running SPL, which overwrites the whole A1 area. Parse the snapshot
offline. Any failed FEL
command leaves device state unknown; do not issue a blind restore or retry
write. A test should still verify the same bytes after each run and restore the
saved 4 KiB region before ending the experiment.

## Limits and next acceptance

The 0x28000 test proves retention for that SRAM C page and one watchdog/FEL
route; the later 0x12000 test separately proves retention for that A1 page
and the same tested route. Neither implies retention after cold reset, power
removal, other reset sources, or every address in those SRAM blocks. The A1
journal is source-tracked and the bounded watchdog/FEL sequence has recovered
and restored it through physical run 012. Physical run 012 demonstrates
visible test-pattern scanout after fixing the missing EL3 CCU security setup
and early R_PIO enable for PL10. The next acceptance is native XNU output or
on-screen text, followed by input; this milestone does not establish either.
There is no external UART connection established here.

Primary hardware references: [Allwinner A64 User Manual V1.1](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf),
[Linux A64 device tree](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi),
and the qualified community [A64 memory-map notes](https://linux-sunxi.org/A64/Memory_map).


## First physical journal capture

The instrumented Image SHA-256
`806bd69fcffa1242d9944a8de11d55f2a34d79e84f06233e3f4ac92ccd1227b1`
was verified in 78 upload/readback chunks, then run with a 16-second watchdog.
After FEL re-enumerated, all 4096 bytes were read before another SPL launch.
The header contains 2074 published records and latest stage 9, after
`arm64_chip_boot` completed MMU, board and early UART setup. The surviving
508-record window has no missing/torn slots and contains the tail of NuttX's
register/task panic dump. Stage 10 (`board_late_initialize`) was not reached.
This establishes a captured early kernel failure before LCD bringup; its
cause is not yet identified because the beginning of the log wrapped away.

Recovery and restoration of the original SRAM page both pass. Evidence:
`work/pinephone-lcd-physical-003/report.json`, `sram-log.bin`, `decoded.json`.
The next diagnostic preserves the first log window to capture the panic cause.
Physical UART reception is still untested: these console bytes were captured
at the software output routine before its UART wait, then retrieved via FEL.


## First-window capture identifies the timer precondition

The second instrumented build retains the first 508 records instead of
replacing them. Physical run `work/pinephone-lcd-physical-004` captures the
assertion at `include/nuttx/timers/oneshot.h:304`: `lower && frequency`.
The caller passes the address of the static `g_arm64_oneshot_lowerhalf` and
obtains frequency from `CNTFRQ_EL0`. This identifies a zero timer frequency
on this direct FEL handoff. The kernel asserts before display bringup; a
longer wait cannot satisfy that failed precondition. The corrective gate is
proper highest-exception-level timer-frequency initialization, followed by a
new bounded run demonstrating progress beyond this assertion.

The first-window capture again has valid journal commits, latest stage 9,
automatic FEL recovery, and a verified restoration of the saved SRAM page.
The display itself remains unvalidated. The first-window and circular-tail
captures are separate binary builds and must not be spliced into a claim of
one complete continuous log.


The next physical run (`pinephone-lcd-physical-005`) sets `CNTFRQ_EL0` to
24,000,000 at EL3. It advances through stage 9 to stage 12 (`fb_register`),
with no captured panic. The camera shows an illuminated blank panel. This
validates clearing the earlier startup assertion, not a complete display or
timer-IRQ implementation. Recovery and SRAM restoration pass again. Display
substage markers are the next diagnostic.


## A1 retention and current journal recommendation

The journal initially used `0x28000` in SRAM C. That page survived a bounded
watchdog-reset/FEL-return test, but it is not suitable for continued logging
once Display Engine initialization transfers SRAM C away from the CPU. The
NuttX A64 DE code writes zero to SRAM Control Register 1 at SYSCTL+`0x4`; the
upstream Linux A64 SRAM driver documents bit 24 of this register as SRAM C's
owner selector (`1` for CPU, `0` for DE2). Thus the transfer can make the whole
SRAM C journal inaccessible independently of which subrange held it.

The current candidate is a 4096-byte page at `0x12000..0x12fff` in SRAM A1.
It is outside the pinned A64 FEL BootROM regions that sunxi-tools saves and
restores when executing SPL: IRQ stack `0x11c00..0x11fff`, stack
`0x15c00..0x16fff`, and the critical `0x17c00..0x17fff` range. A64's reported
FEL scratchpad is `0x17e00`; `sunxi-fel read` issues a direct FEL memory-read
request into a host buffer. The 8192-byte SD `fel-sdboot.sunxi` trampoline is
loaded at `0x10000..0x11fff`; its code branches back to the BootROM FEL entry
and does not touch `0x12000`.

This is a strict capture-before-SPL contract: U-Boot's configured SPL load
area is all of A1 (`0x10000..0x17fff`), so SPL overwrites `0x12000`. After a
watchdog return, read the A1 page from FEL before invoking `sunxi-fel spl` or
any command that loads code there. Do not use the page across SPL execution.
SRAM A2 is not a substitute: `0x40000..0x43fff` is the ARISC exception-vector
area, while A2 begins at `0x44000`, is secure-only in the Allwinner TF-A map,
and overlaps the SPL stack space ending at `0x54000`.

On PinePhone v1.2a, `work/pinephone-sram-a1-retention-001/report.json`
records a bounded test of `0x12000`: the original 4096 bytes were saved, a
pattern was written and verified, the whole-system watchdog reset, and the
same page was read after FEL re-enumerated (`003:020` to `003:021`) before any
SPL launch. The before/after pattern hashes match
(`76d600e0d6d8aa8b09af343059f360a120a492d95b24b9f4f128cbdef6ea5c9f`); the
original page was restored and verified
(`3899725132d627b4af11630f243edd6d6efa9f53ee56329ed43d4a5b07e5d05e`). The
test reports `retained: true` and `restored: true`; no storage contents were
written. This is one tested page and reset path, not a claim about all of A1.

The source contract is pinned to local `work/sunxi-tools` revision
`d7bbd172a5da601a08f94479de308c6fb714a19a`. Its `soc_info.c` lists the exact
A64 swap regions, load address `0x10000`, and scratch address `0x11000`; its
`fel.c`/`fel_lib.c` implement `read` as an AW_FEL_1_READ request. The SD stub
used in the physical boot is 8192 bytes with SHA-256
`7b258cddd38804f5d3c7f5fe13f4bf77387795822e5e651bca01239ab2ca829d` (see
`docs/63-pinephone-fel-iteration.md`). These source contracts plus the
retention test justify using `0x12000` for post-watchdog capture when the
read-before-SPL sequence is followed.

Patch 0008 moved the NuttX journal implementation to physical `0x12000` in
`arm64_head.S` and `a64_boottrace.h`; its built Image hash is
`1f6fb8c9f6c205e1d7add8a7aa140fcb1114d1f8d9fedf8293ae7c61a6d08383`.
Physical run 008 captured and restored this relocated page before SPL, then
recovered to FEL device `003:022`.

## Latest bounded display breadcrumb run

Physical run `work/pinephone-lcd-physical-006` ends at stage 18, TCON0
initialization entry. The current NuttX `up_udelay` path busy-reads
`CNTVCT_EL0`; it does not wait for the scheduler tick or timer IRQ. Thus a
missing GIC delivery alone should not explain a delay-loop stall, although a
stopped counter or MMIO access failure remains possible.

Run `work/pinephone-lcd-physical-007` advanced through TCON0 initialization,
then recorded a PMIC-related status of `-1` and `fb_register()` status `-1`.
Its later test-pattern markers came from an unconditional call after the
failed registration and do not prove panel rendering. Recovery and SRAM C
restoration completed.

Physical run `work/pinephone-lcd-physical-008` uses the relocated A1 journal
and advances further. Its valid stage/status records show TCON0 init, panel
reset, RSB access, PMIC initialization, first delay, DSI enable, D-PHY enable,
second reset, second delay, ST7703 panel initialization, and DSI start all
returning success. The PMIC ID is `0x51` and is accepted. Display Engine init
then returns `-1` at its PLL-lock wait; `fb_register()` returns `-1`, and
the last valid stage is `fb_register_return` (stage 13). This is not a
successful framebuffer or rendered-pattern result.

The physical008 camera capture `frame-032.jpg` shows the phone with a dark
screen and no verified pattern. Later runs isolated and corrected the PLL
lock failure, then found a separate R_PIO ordering issue in the PL10 backlight
path.

## PLL security attribution and lock recovery

Physical run `work/pinephone-lcd-physical-009` recorded PLL_DE as zero from
non-secure EL1 before programming, immediately after programming, and after
the bounded lock wait. Read-only FEL checks after watchdog recovery reported
the CCU security switch as zero and PLL_DE at its documented reset value
`0x03006207` (alongside PLL_CPU `0x90001000` and PLL_VIDEO0 `0x03006207`).
This ruled out the earlier hypothesis that the factor value alone explained
the timeout: the normal-world reads and write did not reach the PLL register.

The Allwinner A64 User Manual documents `CCU_SEC_SWITCH_REG` at CCU+`0x2f0`,
reset value zero; its bit 0 assigns PLL registers to Secure when zero and
Non-secure when one, and the protected register list includes PLL_DE. The
same manual lists PLL_DE_CTRL reset value `0x03006207` and bit 28 as the
read-only stable-lock indicator. TF-A's pinned Allwinner setup writes `0x7`
to the CCU security switch before entering normal world, publishing PLL,
bus-clock, and MBUS registers to Non-secure software. The direct FEL → SPL →
NuttX handoff had skipped that BL31 setup. These references explain the
readback evidence; the manual does not specify the exact behavior of a
blocked non-secure PLL access.

- [Allwinner A64 User Manual](https://files.pine64.org/doc/datasheet/pine64/Allwinner_A64_User_Manual_V1.0.pdf), §3.3.5.12 and §3.3.5.91
- [TF-A security setup at pinned commit](https://github.com/ARM-software/arm-trusted-firmware/blob/49d98cd549c3e2cb5fa4316e1ed365af4d95d9ba/plat/allwinner/common/sunxi_security.c)
- [TF-A A64 CCU register header](https://github.com/ARM-software/arm-trusted-firmware/blob/49d98cd549c3e2cb5fa4316e1ed365af4d95d9ba/plat/allwinner/sun50i_a64/include/sunxi_ccu.h)

Patch 0010 adds a narrow EL3 read-modify-write of CCU security bits 0–2,
preserving other bits. Its stages 52 and 53 were overwritten by the then
fixed-slot EL1 stage-3 journal write. Patch 0011 changes stage 3 to append
after existing records. Physical run 011 verifies the event sequence now
contains both EL3 security markers followed by stage 3. This is an early
boot breadcrumb ordering fix, separate from the CCU security change.

Physical run `work/pinephone-lcd-physical-010` confirms the PLL result after
the EL3 setup: stage 49 read `0x03006207`, stage 50 read back
`0x81001701` immediately after the NuttX write, and stage 51 read
`0x91001701` after the wait, with lock bit 28 set. DE init, render, and
`fb_register()` all returned zero, and the guarded test-pattern routine
completed. The camera still showed a dark phone screen, so a successful
register path and framebuffer render did not yet prove visible output.

## PL10 backlight gate ordering and visible test pattern

Physical run `work/pinephone-lcd-physical-011` captured the R_PRCM APB0 gate
as `0x80` and reset as `0` before backlight initialization. APB0 bit 0 is the
R_PIO gate/reset. The PL8–15 mux readback was `0x00077777` both before and
after the backlight call, despite the PWM control/period registers being
programmed. In this standalone FEL path, `a64_rsb_init()` enabled the shared
R_PIO gate/reset only later during PMIC setup. That made the PL10 mux write a
concrete ordering problem. PH10 is on the main PIO bank; it is not gated by
this R_PIO path.

Patch 0013 enables only R_PIO APB0 bit 0, preserving other APB0 users, before
configuring PL10. Physical run `work/pinephone-lcd-physical-012` then read
PL8–15 mux `0x00077777` before and `0x00077277` after the backlight call,
consistent with the PL10 mode change taking effect. Its camera frame
`frame-032.jpg` visibly shows the RGB color pattern with the white overlay
and circle. This establishes visible physical test-pattern scanout on the
PinePhone display in this diagnostic path.

The physical012 image SHA-256 is
`6396399df575c5b77910fefc6b3e4a6bd29b038f4ba57058501c45eb129949f6`;
the bounded run recovered to FEL and restored the saved A1 journal page.
The display result is still a diagnostic test pattern, not XNU output or
on-screen text, and does not establish touch input or a complete interactive
system.

## AArch32 display handoff stages

AHV-022 adds stage73 (A64 producer ready), 80 (A32 entry), 81 (descriptor
accepted), 82/83 (completed draws), and 84 (rejection). The A32 writer uses the
same committed-record format at `0x12000`. Physical run015 reaches stage83;
its stage80 status records CPSR `0x1d3`. See [the handoff report](69-pinephone-aarch32-display-handoff.md).
