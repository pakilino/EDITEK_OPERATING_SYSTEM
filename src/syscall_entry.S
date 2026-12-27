.text
.global editek_syscall_stub
.type editek_syscall_stub,@function
.extern editek_syscall_dispatch
editek_syscall_stub:
    cld
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rbp
    pushq %rdi
    pushq %rsi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp,%rdi
    movq %rsp,%r12
    andq $-16,%rsp
    sti
    call editek_syscall_dispatch
    movq %r12,%rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rsi
    popq %rdi
    popq %rbp
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    iretq
.size editek_syscall_stub,.-editek_syscall_stub

.global editek_enter_user_mode
.type editek_enter_user_mode,@function
editek_enter_user_mode:
    cli
    movw $0x1b,%ax
    movw %ax,%ds
    movw %ax,%es
    pushq $0x1b
    pushq %rsi
    pushq $0x202
    pushq $0x23
    pushq %rdi
    iretq
.size editek_enter_user_mode,.-editek_enter_user_mode

.section .note.GNU-stack,"",@progbits
