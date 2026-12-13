/* SPDX-License-Identifier: MIT */
OUTPUT_FORMAT(elf32-littlearm)
OUTPUT_ARCH(arm)
ENTRY(_start)
SECTIONS
{
  . = 0x10000;
  .text : { KEEP(*(.text.entry)) *(.text*) }
  /DISCARD/ : { *(.ARM.attributes) *(.comment) *(.note*) *(.eh_frame*) }
  ASSERT(SIZEOF(.text) <= 0x1000, "FEL SRAM probe exceeds 4096 bytes")
}
