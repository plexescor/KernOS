OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)

PHDRS
{
    text    PT_LOAD FLAGS(5);   /* r-x */
    rodata  PT_LOAD FLAGS(4);   /* r-- */
    data    PT_LOAD FLAGS(6);   /* rw- */
}

SECTIONS {
    . = 0xFFFFFFFF80000000;

    .limine_requests : {
        . = ALIGN(8);
        KEEP(*(.limine_requests_start))
        . = ALIGN(8);
        KEEP(*(.limine_requests))
        . = ALIGN(8);
        KEEP(*(.limine_requests_end))
    } :text

    .text : {
        *(.text*)
    } :text

    . = ALIGN(0x1000); 

    .rodata : {
        *(.rodata*)
    } :rodata

    .init_array : ALIGN(8) {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*) SORT_BY_INIT_PRIORITY(.ctors.*)))
        KEEP(*(.init_array .ctors))
        PROVIDE_HIDDEN(__init_array_end = .);
    } :rodata

    . = ALIGN(0x1000); 
    
    .data : {
        *(.data*)
    } :data

    .bss : {
        *(COMMON)
        *(.bss*)
    } :data
}