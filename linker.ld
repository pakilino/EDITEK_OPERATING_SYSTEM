ENTRY(kmain)

KERNEL_VMA = 0xffffffff80000000;

PHDRS
{
    requests PT_LOAD FLAGS(6); /* PF_R | PF_W */
    text     PT_LOAD FLAGS(5); /* PF_R | PF_X */
    rodata   PT_LOAD FLAGS(4); /* PF_R */
    data     PT_LOAD FLAGS(6); /* PF_R | PF_W */
}

SECTIONS
{
    . = KERNEL_VMA;

    .limine_requests : ALIGN(8) {
        KEEP(*(.limine_requests_start))
        KEEP(*(.limine_requests))
        KEEP(*(.limine_requests_end))
    } :requests

    .text : ALIGN(4K) {
        *(.text .text.*)
    } :text

    .rodata : ALIGN(4K) {
        *(.rodata .rodata.*)
    } :rodata

    .data : ALIGN(4K) {
        *(.data .data.*)
    } :data

    .bss : ALIGN(4K) {
        *(COMMON)
        *(.bss .bss.*)
    } :data

    /DISCARD/ : {
        *(.eh_frame*)
        *(.note .note.*)
        *(.comment)
    }
}
