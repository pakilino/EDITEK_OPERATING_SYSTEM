.section .rodata.user_test,"a",@progbits
.global editek_user_test_start
.global editek_user_test_end
editek_user_test_start:
    xorq %rdi,%rdi
    movq $0,%rax
    int $0x80
    testq %rax,%rax
    jz .Luser_fail

    movq $0x500000,%rdi
    movq $4,%rsi
    movq $1,%rax
    int $0x80
    cmpq $-1,%rax
    jne .Luser_fail

    leaq .Luser_message(%rip),%rdi
    movq $(.Luser_message_end-.Luser_message),%rsi
    movq $1,%rax
    int $0x80
    cmpq $(.Luser_message_end-.Luser_message),%rax
    jne .Luser_fail

    cmpb $0,editek_user_test_file_test_enabled(%rip)
    je .Luser_file_test_done
    leaq .Luser_path(%rip),%rdi
    movq $3,%rsi
    movq $3,%rax
    int $0x80
    cmpq $3,%rax
    jl .Luser_fail
    movq %rax,%r12
    subq $128,%rsp
    movq %r12,%rdi
    movq %rsp,%rsi
    movq $64,%rdx
    movq $4,%rax
    int $0x80
    testq %rax,%rax
    jle .Luser_fail
    movq %rax,%r13
    movq %r13,%rsi
    movq %rsp,%rdi
    movq $1,%rax
    int $0x80
    movq %r12,%rdi
    movq %rsp,%rsi
    movq %r13,%rdx
    movq $6,%rax
    int $0x80
    cmpq %r13,%rax
    jne .Luser_fail
    movq %r12,%rdi
    movq $5,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    addq $128,%rsp

.Luser_file_test_done:
    xorq %rdi,%rdi
    movq $2,%rax
    int $0x80
.Luser_halt:
    jmp .Luser_halt

.Luser_fail:
    movq $1,%rdi
    movq $2,%rax
    int $0x80
    jmp .Luser_halt

.Luser_message:
    .ascii "EDITEK USER MODE: SYSTEM CALLS PASS\r\n"
.Luser_message_end:
.Luser_path:
    .asciz "/SYSTEM/SYSREAD.TMP"
.global editek_user_test_file_test_enabled
editek_user_test_file_test_enabled:
    .byte 1
editek_user_test_end:

.section .note.GNU-stack,"",@progbits
