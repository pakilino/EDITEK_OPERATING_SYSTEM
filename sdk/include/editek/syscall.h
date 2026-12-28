#ifndef EDITEK_USER_SYSCALL_H
#define EDITEK_USER_SYSCALL_H

#include <stddef.h>
#include <stdint.h>

#define EDI_SYS_GETPID 0u
#define EDI_SYS_WRITE  1u
#define EDI_SYS_EXIT   2u
#define EDI_SYS_WRITE_MAX 128u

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

static inline uint64_t editek_getpid(void) {
    return (uint64_t)editek_syscall3(EDI_SYS_GETPID, 0, 0, 0);
}

static inline int64_t editek_write(const void *buffer, size_t length) {
    if (!buffer && length) return -1;
    const uint8_t *bytes = (const uint8_t *)buffer;
    size_t written = 0;
    while (written < length) {
        size_t chunk = length - written;
        if (chunk > EDI_SYS_WRITE_MAX) chunk = EDI_SYS_WRITE_MAX;
        int64_t result = editek_syscall3(EDI_SYS_WRITE,
            (uint64_t)(uintptr_t)(bytes + written), chunk, 0);
        if (result < 0 || (size_t)result != chunk)
            return written ? (int64_t)written : -1;
        written += chunk;
    }
    return (int64_t)written;
}

__attribute__((noreturn))
static inline void editek_exit(int status) {
    (void)editek_syscall3(EDI_SYS_EXIT, (uint64_t)(int64_t)status, 0, 0);
    for (;;) __asm__ volatile("cli; hlt");
}

#endif
