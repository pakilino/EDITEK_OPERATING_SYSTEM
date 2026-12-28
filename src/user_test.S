.section .rodata.user_test,"a",@progbits
.global editek_user_test_start
.global editek_user_test_end
editek_user_test_start:
    xorq %rdi,%rdi
    movq $0,%rax
    int $0x80
    testq %rax,%rax
    jz .Luser_fail

    movq $22,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

    xorq %rdi,%rdi
    movq $23,%rax
    int $0x80
    testq %rax,%rax
    jle .Luser_fail
    movq %rax,%rbx
    leaq 8192(%rbx),%rdi
    movq $23,%rax
    int $0x80
    leaq 8192(%rbx),%rcx
    cmpq %rcx,%rax
    jne .Luser_fail
    movb $0x5A,(%rbx)
    cmpb $0x5A,(%rbx)
    jne .Luser_fail
    movq %rbx,%rdi
    movq $23,%rax
    int $0x80
    cmpq %rbx,%rax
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

    cmpb $0,editek_user_test_file_test_enabled(%rip)
    je .Luser_create_test
    leaq .Luser_path(%rip),%rdi
    movq $6,%rsi
    movq $3,%rax
    int $0x80
    cmpq $3,%rax
    jl .Luser_fail
    movq %rax,%r14
    movq %r14,%rdi
    movq $5,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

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
    movq $0x1000000,%rsi
    movq $10,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    movq %r12,%rdi
    xorq %rsi,%rsi
    movq $10,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    movq %r12,%rdi
    xorq %rsi,%rsi
    movq $11,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    leaq .Luser_truncate_data(%rip),%rsi
    movq $(.Luser_truncate_data_end-.Luser_truncate_data),%rdx
    movq %r12,%rdi
    movq $6,%rax
    int $0x80
    cmpq $(.Luser_truncate_data_end-.Luser_truncate_data),%rax
    jne .Luser_fail

    movq %r12,%rdi
    movq $5,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    addq $128,%rsp

.Luser_create_test:
    cmpb $0,editek_user_test_create_test_enabled(%rip)
    je .Luser_directory_test
    leaq .Luser_bad_parent_path(%rip),%rdi
    movq $6,%rsi
    movq $3,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    leaq .Luser_traversal_path(%rip),%rdi
    movq $6,%rsi
    movq $3,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    leaq .Luser_create_path(%rip),%rdi
    movq $6,%rsi
    movq $3,%rax
    int $0x80
    cmpq $3,%rax
    jl .Luser_fail
    movq %rax,%r12
    leaq .Luser_create_data(%rip),%rsi
    movq $(.Luser_create_data_end-.Luser_create_data),%rdx
    movq %r12,%rdi
    movq $6,%rax
    int $0x80
    cmpq $(.Luser_create_data_end-.Luser_create_data),%rax
    jne .Luser_fail
    movq %r12,%rdi
    movq $5,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

.Luser_directory_test:
    cmpb $0,editek_user_test_directory_test_enabled(%rip)
    je .Luser_mkdir_test
    leaq .Luser_system_path(%rip),%rdi
    movq $8,%rsi
    movq $3,%rax
    int $0x80
    cmpq $3,%rax
    jl .Luser_fail
    movq %rax,%r12
    subq $64,%rsp
    movq %r12,%rdi
    movq $0x500000,%rsi
    movq $7,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    movq %r12,%rdi
    movq %rsp,%rsi
    movq $7,%rax
    int $0x80
    cmpq $1,%rax
    jne .Luser_fail
    cmpl $0,(%rsp)
    je .Luser_fail
    cmpb $0,4(%rsp)
    je .Luser_fail
    movq %r12,%rdi
    movq $5,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    addq $64,%rsp

.Luser_mkdir_test:
    cmpb $0,editek_user_test_mkdir_test_enabled(%rip)
    je .Luser_window_test
    leaq .Luser_mkdir_path(%rip),%rdi
    movq $8,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    leaq .Luser_mkdir_path(%rip),%rdi
    movq $8,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail

.Luser_rename_test:
    cmpb $0,editek_user_test_rename_test_enabled(%rip)
    je .Luser_window_test
    leaq .Luser_rename_old_path(%rip),%rdi
    movq $6,%rsi
    movq $3,%rax
    int $0x80
    cmpq $3,%rax
    jl .Luser_fail
    movq %rax,%r12
    leaq .Luser_rename_data(%rip),%rsi
    movq $(.Luser_rename_data_end-.Luser_rename_data),%rdx
    movq %r12,%rdi
    movq $6,%rax
    int $0x80
    cmpq $(.Luser_rename_data_end-.Luser_rename_data),%rax
    jne .Luser_fail
    movq %r12,%rdi
    movq $5,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    leaq .Luser_rename_old_path(%rip),%rdi
    leaq .Luser_rename_new_path(%rip),%rsi
    movq $12,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    leaq .Luser_rename_old_path(%rip),%rdi
    leaq .Luser_rename_new_path(%rip),%rsi
    movq $12,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    leaq .Luser_mkdir_path(%rip),%rdi
    leaq .Luser_rename_cycle_path(%rip),%rsi
    movq $12,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    leaq .Luser_rename_new_path(%rip),%rdi
    leaq .Luser_rename_collision_path(%rip),%rsi
    movq $12,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail

.Luser_copy_test:
    cmpb $0,editek_user_test_copy_test_enabled(%rip)
    je .Luser_window_test
    leaq .Luser_rename_new_path(%rip),%rdi
    leaq .Luser_copy_path(%rip),%rsi
    movq $13,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    leaq .Luser_rename_new_path(%rip),%rdi
    leaq .Luser_copy_path(%rip),%rsi
    movq $13,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail

.Luser_window_test:
    cmpb $0,editek_user_test_window_test_enabled(%rip)
    je .Luser_remove_test
    leaq .Luser_window_title(%rip),%rdi
    movq $160,%rsi
    movq $100,%rdx
    movq $14,%rax
    int $0x80
    testq %rax,%rax
    jle .Luser_fail
    movq %rax,%r15
    subq $32,%rsp
    movq %r15,%rdi
    movabsq $0x400000000000,%rsi
    movq $19,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    movq %r15,%rdi
    movq %rsp,%rsi
    movq $19,%rax
    int $0x80
    cmpq $1,%rax
    jne .Luser_fail
    cmpl $1,0(%rsp)
    jne .Luser_fail
    movq %r15,%rdi
    movq %rsp,%rsi
    movq $19,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    addq $32,%rsp
    movq %r15,%rdi
    leaq .Luser_window_rect(%rip),%rsi
    movq $15,%rax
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
    movq $16,%rax
    int $0x80
    addq $32,%rsp
    testq %rax,%rax
    jne .Luser_fail
    movq %r15,%rdi
    movq $17,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    subq $32,%rsp
    movl $0x4C4C4548,0(%rsp)
    movb $0x4F,4(%rsp)
    movabsq $0x400000000000,%rdi
    movq $5,%rsi
    movq $20,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    movq %rsp,%rdi
    movq $5,%rsi
    movq $20,%rax
    int $0x80
    cmpq $5,%rax
    jne .Luser_fail
    movabsq $0x400000000000,%rdi
    movq $5,%rsi
    movq $21,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    leaq 8(%rsp),%rdi
    movq $5,%rsi
    movq $21,%rax
    int $0x80
    cmpq $5,%rax
    jne .Luser_fail
    cmpl $0x4C4C4548,8(%rsp)
    jne .Luser_fail
    cmpb $0x4F,12(%rsp)
    jne .Luser_fail
    addq $32,%rsp
    movq %r15,%rdi
    movq $18,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

.Luser_remove_test:
    cmpb $0,editek_user_test_remove_test_enabled(%rip)
    je .Luser_file_test_done
    leaq .Luser_root_path(%rip),%rdi
    movq $9,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    leaq .Luser_system_path(%rip),%rdi
    movq $9,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail

    leaq .Luser_remove_path(%rip),%rdi
    movq $6,%rsi
    movq $3,%rax
    int $0x80
    cmpq $3,%rax
    jl .Luser_fail
    movq %rax,%r12
    leaq .Luser_remove_data(%rip),%rsi
    movq $(.Luser_remove_data_end-.Luser_remove_data),%rdx
    movq %r12,%rdi
    movq $6,%rax
    int $0x80
    cmpq $(.Luser_remove_data_end-.Luser_remove_data),%rax
    jne .Luser_fail
    leaq .Luser_remove_path(%rip),%rdi
    movq $9,%rax
    int $0x80
    testq %rax,%rax
    jns .Luser_fail
    movq %r12,%rdi
    movq $5,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail
    leaq .Luser_remove_path(%rip),%rdi
    movq $9,%rax
    int $0x80
    testq %rax,%rax
    jne .Luser_fail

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
.Luser_truncate_data:
    .ascii "EDITEK USER TRUNCATE SYSCALL PASS\r\n"
.Luser_truncate_data_end:
.Luser_system_path:
    .asciz "/SYSTEM"
.Luser_root_path:
    .asciz "/"
.Luser_remove_path:
    .asciz "/SYSTEM/SYSREMOVE.TMP"
.Luser_remove_data:
    .ascii "EDITEK USER REMOVE SYSCALL PASS\r\n"
.Luser_remove_data_end:
.Luser_mkdir_path:
    .asciz "/SYSTEM/USERDIR.TMP"
.Luser_rename_old_path:
    .asciz "/SYSTEM/USERDIR.TMP/OLD.TXT"
.Luser_rename_new_path:
    .asciz "/SYSTEM/RENAMED.TMP"
.Luser_copy_path:
    .asciz "/SYSTEM/COPIED.TMP"
.Luser_rename_cycle_path:
    .asciz "/SYSTEM/USERDIR.TMP/CHILD"
.Luser_rename_collision_path:
    .asciz "/SYSTEM/README.TXT"
.Luser_window_title:
    .asciz "EDITEK USER WINDOW"
.Luser_window_rect:
    .long 0,0,160,100,0x00112233
.Luser_window_text:
    .asciz "EDITEK GUI"
.Luser_rename_data:
    .ascii "EDITEK USER RENAME SYSCALL PASS\r\n"
.Luser_rename_data_end:
.Luser_create_path:
    .asciz "/SYSTEM/SYSCREATE.TMP"
.Luser_bad_parent_path:
    .asciz "/SYSTEM/MISSING/FILE.TMP"
.Luser_traversal_path:
    .asciz "/SYSTEM/../ESCAPE.TMP"
.Luser_create_data:
    .ascii "EDITEK USER CREATE SYSCALL PASS\r\n"
.Luser_create_data_end:
.global editek_user_test_file_test_enabled
editek_user_test_file_test_enabled:
    .byte 1
.global editek_user_test_create_test_enabled
editek_user_test_create_test_enabled:
    .byte 1
.global editek_user_test_directory_test_enabled
editek_user_test_directory_test_enabled:
    .byte 1
.global editek_user_test_mkdir_test_enabled
editek_user_test_mkdir_test_enabled:
    .byte 1
.global editek_user_test_remove_test_enabled
editek_user_test_remove_test_enabled:
    .byte 1
.global editek_user_test_rename_test_enabled
editek_user_test_rename_test_enabled:
    .byte 1
.global editek_user_test_copy_test_enabled
editek_user_test_copy_test_enabled:
    .byte 1
.global editek_user_test_window_test_enabled
editek_user_test_window_test_enabled:
    .byte 1
editek_user_test_end:

.section .note.GNU-stack,"",@progbits
