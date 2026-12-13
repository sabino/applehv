ENTRY(_start)
SECTIONS
{
    . = 0x43000000;
    .text : { KEEP(*(.text.entry)) }
    /DISCARD/ : { *(.note*) *(.comment*) *(.eh_frame*) }
}
