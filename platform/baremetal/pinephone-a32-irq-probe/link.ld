/* SPDX-License-Identifier: MIT */
ENTRY(_image_start)
SECTIONS {
    . = 0;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    . = 0x180000;             /* Loaded at 0x40080000; A32 at 0x40200000. */
    .a32 : { KEEP(*(.a32_blob)) }
    /DISCARD/ : { *(.comment*) *(.note*) *(.eh_frame*) }
    __image_end = .;
}
