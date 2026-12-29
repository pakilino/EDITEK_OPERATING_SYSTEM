#ifndef EDITEK_SDK_SYSCALL_H
#define EDITEK_SDK_SYSCALL_H

#include <stddef.h>
#include <stdint.h>

#define EDI_SYS_GETPID 0u
#define EDI_SYS_WRITE  1u
#define EDI_SYS_EXIT   2u
#define EDI_SYS_YIELD  3u
#define EDI_SYS_FILE_READ 4u
#define EDI_SYS_FILE_WRITE 5u
#define EDI_SYS_FILE_DELETE 6u
#define EDI_SYS_FILE_IO_MAX 512u
#define EDI_SYS_WRITE_MAX 128u

static inline int64_t editek_syscall0(uint64_t number) {
    register uint64_t rax __asm__("rax") = number;
    __asm__ volatile("int $0x80"
                     : "+a"(rax)
                     :
                     : "memory", "cc");
    return (int64_t)rax;
}

static inline int64_t editek_syscall1(uint64_t number, uint64_t arg1) {
    register uint64_t rax __asm__("rax") = number;
    register uint64_t rdi __asm__("rdi") = arg1;
    __asm__ volatile("int $0x80"
                     : "+a"(rax)
                     : "D"(rdi)
                     : "memory", "cc");
    return (int64_t)rax;
}

static inline int64_t editek_syscall2(uint64_t number,
                                      uint64_t arg1,
                                      uint64_t arg2) {
    register uint64_t rax __asm__("rax") = number;
    register uint64_t rdi __asm__("rdi") = arg1;
    register uint64_t rsi __asm__("rsi") = arg2;
    __asm__ volatile("int $0x80"
                     : "+a"(rax)
                     : "D"(rdi), "S"(rsi)
                     : "memory", "cc");
    return (int64_t)rax;
}

static inline int64_t editek_syscall3(uint64_t number,
                                      uint64_t arg1,
                                      uint64_t arg2,
                                      uint64_t arg3) {
    register uint64_t rax __asm__("rax") = number;
    register uint64_t rdi __asm__("rdi") = arg1;
    register uint64_t rsi __asm__("rsi") = arg2;
    register uint64_t rdx __asm__("rdx") = arg3;
    __asm__ volatile("int $0x80"
                     : "+a"(rax)
                     : "D"(rdi), "S"(rsi), "d"(rdx)
                     : "memory", "cc");
    return (int64_t)rax;
}

static inline int64_t editek_getpid(void) {
    return editek_syscall0(EDI_SYS_GETPID);
}

static inline int64_t editek_write(const void *buffer, size_t length) {
    if (!buffer || !length || length > EDI_SYS_WRITE_MAX) return -1;
    return editek_syscall2(EDI_SYS_WRITE,
        (uint64_t)(uintptr_t)buffer, (uint64_t)length);
}

static inline int64_t editek_file_read(const char *name,
                                           void *buffer, size_t capacity) {
    if (!name || !buffer || !capacity || capacity > EDI_SYS_FILE_IO_MAX)
        return -1;
    return editek_syscall3(EDI_SYS_FILE_READ,
        (uint64_t)(uintptr_t)name, (uint64_t)(uintptr_t)buffer,
        (uint64_t)capacity);
}

static inline int64_t editek_file_write(const char *name,
                                        const void *buffer, size_t length) {
    if (!name || !buffer || !length || length > EDI_SYS_FILE_IO_MAX)
        return -1;
    return editek_syscall3(EDI_SYS_FILE_WRITE,
        (uint64_t)(uintptr_t)name, (uint64_t)(uintptr_t)buffer,
        (uint64_t)length);
}

static inline int64_t editek_file_delete(const char *name) {
    if (!name) return -1;
    return editek_syscall1(EDI_SYS_FILE_DELETE, (uint64_t)(uintptr_t)name);
}

static inline int64_t editek_yield(void) {
    return editek_syscall0(EDI_SYS_YIELD);
}

static inline __attribute__((noreturn)) void editek_exit(int code) {
    (void)editek_syscall1(EDI_SYS_EXIT, (uint64_t)(int64_t)code);
    for (;;) __asm__ volatile("pause");
}

#endif
