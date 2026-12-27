.section .text
.global editek_gdt_load
.type editek_gdt_load, @function
editek_gdt_load:
    /* rdi points to the packed 10-byte GDTR operand. */
    lgdt (%rdi)

    /* Reload CS through a far return, then reload data segments. */
    pushq $0x08
    leaq .Lreload_cs(%rip), %rax
    pushq %rax
    lretq

.Lreload_cs:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss

    /* TSS descriptor occupies GDT entries 5 and 6. */
    movw $0x28, %ax
    ltr %ax
    ret
.size editek_gdt_load, .-editek_gdt_load

.section .note.GNU-stack,"",@progbits
