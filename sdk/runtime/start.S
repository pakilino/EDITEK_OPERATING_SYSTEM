.section .text.start,"ax",@progbits
.global _start
.type _start,@function
.extern main
_start:
    xorq %rbp,%rbp
    call main
    movl %eax,%edi
    movl $2,%eax
    int $0x80
1:
    cli
    hlt
    jmp 1b
.size _start,.-_start
.section .note.GNU-stack,"",@progbits
