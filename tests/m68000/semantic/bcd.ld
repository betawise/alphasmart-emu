/* The DebugTool dispatcher patches its own instruction slot. */
ENTRY(_start)
PHDRS {
    image PT_LOAD FLAGS(7);
}
SECTIONS {
    . = 0x4000;
    .text : { *(.text) } :image
    .bss : { *(.bss) }
}
