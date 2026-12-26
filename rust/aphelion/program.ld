ENTRY(_start)

PHDRS
{
    code PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x400000;
    __code_begin = .;
    .text : { KEEP(*(.text.start)) *(.text .text.*) } :code
    .rodata : { *(.rodata .rodata.*) } :code
    __code_end = .;

    . = __code_begin + 0x400000;
    __data_begin = .;
    .data : { *(.data.rel.ro .data.rel.ro.*) *(.got .got.*) *(.data .data.*) } :data
    .init_array : { *(.init_array*) *(.ctors*) } :data
    .bss : { *(.bss .bss.* COMMON) } :data
    __data_end = .;

    /DISCARD/ : { *(.comment) *(.note*) *(.gnu*) *(.dynamic) *(.plt*) *(.interp) *(.eh_frame*) *(.gcc_except_table*) }
}

ASSERT(__code_end <= __data_begin, "the code of an Aphelion program runs into its data")
ASSERT(SIZEOF(.init_array) == 0, "start-up constructors are not supported in Aphelion programs")
