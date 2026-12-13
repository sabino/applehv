ENTRY(_start)
SECTIONS {
    . = 0x40080000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    . = ALIGN(16);
    __bss_start = .;
    .bss (NOLOAD) : { *(.bss*) *(COMMON) . = ALIGN(16); }
    __bss_end = .;
    . = ALIGN(16);
    .stack (NOLOAD) : { . += 0x4000; }
    __stack_top = .;
    /DISCARD/ : { *(.comment) *(.eh_frame*) }
}
