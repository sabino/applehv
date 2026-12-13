/* SPDX-License-Identifier: MIT */
ENTRY(a32_display_entry)
SECTIONS {
    . = 0x43000000;
    .text : { KEEP(*(.text.boot)) *(.text*) *(.rodata*) . = ALIGN(4); }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.comment*) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) }
    ASSERT(. <= 0x43010000, "AArch32 display payload exceeds 64 KiB")
}
