# Original AArch32 display sentinel

Build using `scripts/build_pinephone_a32_display_handoff.py --out NEW_DIRECTORY`.
The standalone image links at `0x43000000`, receives the physical AHFB v1
record at `0x43200000` in r0, and requires masked AArch32 SVC with MMU and
data cache disabled. It installs its own vector table and stack, validates the
record and CPU state, then draws diagnostic text in the existing scanout.

The renderer is the original portable framebuffer console. No Apple software,
filesystem, peripheral initialization or storage access is included. The caller
must reserve the named ranges, initialize the display, publish cached writes
and arrange bounded watchdog recovery. SRAM journal stages 80–84 distinguish
entry, descriptor acceptance, both completed draws and rejection.

See [the handoff report](../../../docs/69-pinephone-aarch32-display-handoff.md)
for measured coverage and limits.
