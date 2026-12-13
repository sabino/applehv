/* SPDX-License-Identifier: MIT */
ENTRY(a32_start)
SECTIONS {
    . = 0x40200000;
    .text : { KEEP(*(.text.boot)) *(.text*) *(.rodata*) }
    .data : { *(.data*) }
    /DISCARD/ : { *(.comment*) *(.note*) *(.ARM.attributes) *(.ARM.exidx*) }
    ASSERT(. < 0x40300000, "AArch32 payload overlaps stack space")
}
