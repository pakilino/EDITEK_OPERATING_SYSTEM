.text
.global editek_context_switch
.type editek_context_switch,@function
editek_context_switch:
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

.extern task_bootstrap
.global editek_preemptive_task_entry
.type editek_preemptive_task_entry,@function
editek_preemptive_task_entry:
    call task_bootstrap
1:
    cli
    hlt
    jmp 1b
.size editek_preemptive_task_entry, .-editek_preemptive_task_entry

.section .note.GNU-stack,"",@progbits
