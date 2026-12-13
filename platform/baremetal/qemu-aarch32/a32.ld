ENTRY(a32_start)
SECTIONS {
    . = 0x40200000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    .rodata : { *(.rodata*) }
    /DISCARD/ : { *(.comment) *(.ARM.attributes) *(.ARM.exidx*) }
    ASSERT(. < 0x40300000, "A32 payload overlaps report")
}
