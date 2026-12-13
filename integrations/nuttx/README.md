# NuttX PinePhone diagnostic integration

Upstream: [Apache NuttX](https://github.com/apache/nuttx), commit
`026f77d940524addbd4b2b278f23765f3e45dd82`.

The external source is Apache-2.0 licensed. Preserve its LICENSE and NOTICE
when preparing or redistributing builds. Patches in this directory modify
that external source; they do not relicense NuttX under the scaffold's MIT
license. Full checkouts and binaries remain in ignored `work/` directories.

`0001-Initialize-PinePhone-UART0-for-direct-FEL-entry.patch` explicitly sets
UART0 clocks, reset and PB8/PB9 function 4 before configuring the console.
Direct FEL entry otherwise depends on UART setup inherited from the SPL.
The direct diagnostic also disables PSCI and its dependent reset command,
because no ATF monitor is loaded in this particular test path.

See [the build recipe](../../docs/64-pinephone-nuttx-lcd-build.md) for toolchain
corrections and exact configuration. See [physical observations](../../docs/66-pinephone-physical-display-iteration.md)
for execution results; a successful cross-build does not validate a panel.

## Direct-FEL diagnostic patch series

Apply numbered patches in order to the pinned NuttX checkout. They add UART0
initialization, a retained boot journal, first-window log retention, EL3 timer
frequency initialization, display-stage diagnostics, preservation of shared
TCON clock/reset bits, RSB initialization with an AXP803 chip-ID check, and
relocation of the journal to SRAM A1, PLL readbacks, the standard A64 EL3
CCU access handoff, stage3 journal appending, pipeline readbacks, and R_PIO
initialization before the PL10 backlight setup. The PMIC patch keeps the existing panel
voltage targets. This series is for the isolated PinePhone diagnostic build;
it is not an XNU display driver.

The latest journal uses `0x12000..0x12fff`. Seed it only after returning SPL,
and read it immediately after watchdog/FEL recovery **before another SPL**.
The older SRAM C location conflicts with display-engine ownership. See
[the journal contract and physical evidence](../../docs/67-pinephone-sram-boot-log.md).

Patch0013 is physically verified with the RGB/overlay test pattern in run012.
This establishes standalone panel operation; XNU integration remains pending.


Patch0014 adds the original portable text renderer to the verified display
sequence. Copy `platform/common/framebuffer-console/framebuffer_console.c` and
its header into the external board source as described in chapter64; keep their
MIT identifiers. The patch cleans cacheable pixel/overlay buffers for DE DMA
and draws eight numbered diagnostic frames. Hardware results are tracked in
[chapter68](../../docs/68-pinephone-physical-console.md).

Patch0019 makes the numbered diagnostic text count configurable for bounded
kernel-entry tests. The default remains eight frames. In the isolated patched
NuttX build, `make -j8 EXTRAFLAGS='-DAHV_BOOT_TEXT_FRAMES=1'` produces one
frame and displays `FRAME 1 / 1`; values outside 1–8 fail compilation. This
changes only the diagnostic display loop and does not alter the A32 payload or
XNU bytes. The one-frame build and source-provenance checks remain in ignored
`work/nuttx-pinephone-lcd-trace-001/framecount-001/`.

Patch0020 replaces the diagnostic handoff with the physical AppleHV selector
backend. Before applying it, copy `boot_selector_backend.c` plus
`platform/baremetal/boot-selector/{menu.c,menu.h,render.c,render.h,run.c,run.h}`
into `boards/arm64/a64/pinephone/src/`. The backend uses the verified display
path, LRADC Volume keys, AXP803 Power-key events and A64 RTC
`GP_DATA_REG0` for a validated choice across reset. SRAM `0x10000..0x17fff`
is deliberately excluded because it overlaps the reviewed U-Boot SPL image.
The physical unattended default route and watchdog recovery are recorded in
[Chapter 109](../../docs/109-iphone313-stage4-and-selector.md).
