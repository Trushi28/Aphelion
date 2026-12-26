ENTRY(_start)

PHDRS
{
    code PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = DEFINED(APX_BASE) ? APX_BASE : 0x400000;
    __code_begin = .;
    .text : { *(.text.start) *(.text .text.*) } :code
    __text_end = .;
    .rodata : { *(.rodata .rodata.*) } :code
    .eh_frame_hdr : { __frame_table = .; *(.eh_frame_hdr) } :code
    .eh_frame : { KEEP(*(.eh_frame)) } :code
    __code_end = .;

    . = __code_begin + 0x400000;
    __data_begin = .;
    .data : { *(.data .data.*) } :data
    .init_array : { *(.init_array*) *(.ctors*) } :data
    .bss : { *(.bss .bss.* COMMON) } :data
    __data_end = .;

    /DISCARD/ : { *(.comment) *(.note*) *(.gnu*) *(.dynamic) *(.got*) *(.plt*) *(.interp) }
}

ASSERT(__code_end <= __data_begin, "the code of an APX program runs into its data")
ASSERT(SIZEOF(.init_array) == 0, "global constructors are not supported in APX programs")
