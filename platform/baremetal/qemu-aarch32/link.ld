ENTRY(_start)
SECTIONS {
    . = 0x40080000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss (NOLOAD) : { *(.bss*) *(COMMON) }
    . = ALIGN(16);
    .stack (NOLOAD) : { . += 0x4000; }
    __stack_top = .;
    ASSERT(. < 0x40200000, "EL2 payload overlaps A32 payload")
    . = 0x40200000;
    .a32 : { KEEP(*(.a32_blob)) }
    ASSERT(. < 0x40300000, "A32 payload overlaps report")
    /DISCARD/ : { *(.comment) *(.eh_frame*) }
}
