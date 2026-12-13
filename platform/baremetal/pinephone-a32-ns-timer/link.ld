/* SPDX-License-Identifier: MIT */
ENTRY(a32_display_entry)
SECTIONS {
    . = 0x43000000;
    .text : { KEEP(*(.text.boot)) *(.text*) *(.rodata*) . = ALIGN(4); }
    .data : { *(.data*) }
    .bss : { . = ALIGN(4); __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; }
    /DISCARD/ : { *(.comment*) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) }
    ASSERT(. <= 0x43010000, "A32 timer probe exceeds 64 KiB")
}
