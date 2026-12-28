.text
.global editek_context_switch
.type editek_context_switch,@function
editek_context_switch:
    fxsave64 (%rdx)
    fxrstor64 (%rcx)
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, (%rdi)
    movq %rsi, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
.size editek_context_switch, .-editek_context_switch
.section .note.GNU-stack,"",@progbits
