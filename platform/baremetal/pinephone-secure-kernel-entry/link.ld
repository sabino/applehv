/* SPDX-License-Identifier: MIT */
ENTRY(_secure_entry)
SECTIONS {
    . = 0x40080000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss (NOLOAD) : { *(.bss*) *(COMMON) }
    ASSERT(. <= 0x40200000, "secure wrapper overlaps AArch32 bootstrap")
    /DISCARD/ : { *(.comment*) *(.note*) *(.eh_frame*) }
}
