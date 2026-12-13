# Bounded framebuffer text

Original MIT-licensed C renderer for caller-owned little-endian XRGB8888
memory. It allocates nothing and has no OS dependencies. The embedded 5×7
font supports letters, digits and basic punctuation; lowercase is displayed
as uppercase and unsupported characters as `?`.

Call `ahv_fbcon_init` with dimensions, byte stride, allocation capacity,
integer scale and foreground/background words. Check its boolean result
before rendering. `clear` clears visible pixels and resets the cursor;
`write`/`putc` wrap at the cell boundary, accept newline/carriage return and
clip past the last row. Row padding is preserved. All four color bytes are
stored; use `0xffRRGGBB` where the physical plane interprets the high byte as
alpha. The caller must keep the initialized descriptor valid and unchanged.

The caller owns mapping validity, synchronization, cache publication and
scanout/VSync. This library does not initialize a display, flush caches,
scroll, or claim that pixel writes became visible. NuttX integration and
physical evidence are in [chapter68](../../../docs/68-pinephone-physical-console.md).

CTest `framebuffer-console` checks bounds, padding, glyph placement, scale,
line handling and invalid layouts. The same source also cross-compiles for
freestanding AArch32 Cortex-A53; physical execution to date uses AArch64.
