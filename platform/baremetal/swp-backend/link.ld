ENTRY(_start)
SECTIONS {
    . = 0x40080000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    .rodata : { *(.rodata*) }
    ASSERT(. < 0x40200000, "EL2 entry overlaps A32 probe")
    . = 0x40200000;
    .a32 : { KEEP(*(.a32_blob)) }
    /DISCARD/ : { *(.comment*) *(.eh_frame*) }
}
