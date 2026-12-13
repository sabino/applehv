/* SPDX-License-Identifier: MIT */
ENTRY(_start)
SECTIONS {
    . = 0x40200000;
    .fixture : { *(.text.boot) *(.text.fixture) }
    . = ALIGN(2048);
    .vectors : { *(.vectors*) }
    . = ALIGN(128);
    .reset : { *(.text) }
    . = ALIGN(8);
    .data : { *(.data) }
    /DISCARD/ : { *(.comment*) *(.note*) }
}
ASSERT(SIZEOF(.reset) > 0 && SIZEOF(.reset) <= 112,
       "Production EL2 reset handler is absent or exceeds its slot")
