ENTRY(a32_start)
SECTIONS {
    . = 0x40200000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    .rodata : { *(.rodata*) }
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) }
    ASSERT(. < 0x40208000, "Probe overlaps executable helper page")
}
