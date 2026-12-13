/* SPDX-License-Identifier: MIT */
ENTRY(_image_start)
SECTIONS {
  /* Guarded booti load address. Compiler-emitted callback tables contain
   * absolute function pointers; linking at zero is not a relocatable Image. */
  . = 0x40080000;
  .text : { KEEP(*(.text.boot)) *(.text*) *(.rodata*) }
  .data : { *(.data*) *(.bss*) }
  /DISCARD/ : { *(.comment*) *(.note*) *(.eh_frame*) }
  __image_end = .;
}
