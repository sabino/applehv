/* SPDX-License-Identifier: MIT */
ENTRY(_image_start)
SECTIONS {
    . = 0;
    .text : { KEEP(*(.text.boot)) *(.text*) *(.rodata*) }
    .data : { *(.data*) }
    /DISCARD/ : { *(.comment*) *(.note*) *(.eh_frame*) }
    __image_end = .;
}
