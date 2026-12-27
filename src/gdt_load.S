.text
.global editek_load_gdt
.type editek_load_gdt,@function
editek_load_gdt:
    lgdt (%rdi)
    /* Reload CS using a far return; the new selector is ring-0 code. */
    pushq $0x08
    leaq .Lgdt_reloaded(%rip), %rax
    pushq %rax
    lretq
.Lgdt_reloaded:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $0x28, %ax
    ltr %ax
    ret
.size editek_load_gdt, .-editek_load_gdt

.section .note.GNU-stack,"",@progbits
