/* SPDX-License-Identifier: MIT */
ENTRY(_image_start)
SECTIONS {
    . = 0x40080000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    __image_end = .;
    /DISCARD/ : { *(.comment*) *(.note*) *(.eh_frame*) }
}
