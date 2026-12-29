.section .rodata.user_test,"a",@progbits
.global editek_user_test_start
.global editek_user_test_end
editek_user_test_start:
    xorq %rdi,%rdi
    movq $0,%rax
    int $0x80
    testq %rax,%rax
    jz .Luser_fail

    movq $3,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

    leaq .Luser_window_title(%rip),%rdi
    movq $160,%rsi
    movq $100,%rdx
    movq $4,%rax
    int $0x80
    testq %rax,%rax
    jle .Luser_fail
    movq %rax,%r15

    movq %r15,%rdi
    leaq .Luser_window_rect(%rip),%rsi
    movq $5,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

    subq $32,%rsp
    movl $8,0(%rsp)
    movl $8,4(%rsp)
    movl $0x00FFFFFF,8(%rsp)
    movl $0,12(%rsp)
    leaq .Luser_window_text(%rip),%rax
    movq %rax,16(%rsp)
    movq %r15,%rdi
    movq %rsp,%rsi
    movq $6,%rax
    int $0x80
    addq $32,%rsp
    testq %rax,%rax
    jne .Luser_fail

    movq %r15,%rdi
    movq $7,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

    subq $32,%rsp
    movq %r15,%rdi
    movq %rsp,%rsi
    movq $9,%rax
    int $0x80
    addq $32,%rsp
    testq %rax,%rax
    jne .Luser_fail

    movq %r15,%rdi
    movq $8,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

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

.Luser_window_title:
    .asciz "EDITEK USER WINDOW"
.Luser_window_rect:
    .long 0,0,160,100,0x00112233
.Luser_window_text:
    .asciz "EDITEK GUI"
.Luser_message:
    .ascii "EDITEK USER MODE: SYSTEM CALLS PASS\r\n"
.Luser_message_end:
editek_user_test_end:

.section .note.GNU-stack,"",@progbits
