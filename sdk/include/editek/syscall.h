#ifndef EDITEK_USER_SYSCALL_H
#define EDITEK_USER_SYSCALL_H

#include <stddef.h>
#include <stdint.h>

#define EDI_SYS_GETPID 0u
#define EDI_SYS_WRITE  1u
#define EDI_SYS_EXIT   2u
#define EDI_SYS_OPEN   3u
#define EDI_SYS_READ   4u
#define EDI_SYS_CLOSE  5u
#define EDI_SYS_WRITE_FILE 6u
#define EDI_SYS_READDIR 7u
#define EDI_SYS_MKDIR 8u
#define EDI_SYS_REMOVE 9u
#define EDI_SYS_SEEK 10u
#define EDI_SYS_TRUNCATE 11u
#define EDI_SYS_RENAME 12u
#define EDI_SYS_COPY_FILE 13u
#define EDI_SYS_COPY_FILE 13u
#define EDI_OPEN_READ  1u
#define EDI_OPEN_WRITE 2u
#define EDI_OPEN_CREATE 4u
#define EDI_OPEN_DIRECTORY 8u
#define EDI_OPEN_READ_WRITE (EDI_OPEN_READ | EDI_OPEN_WRITE)
#define EDI_SYS_WRITE_MAX 128u
#define EDI_SYS_READ_MAX 512u
#define EDI_DIRENT_DIRECTORY 1u
#define EDI_DIRENT_FILE 2u

typedef struct {
    uint32_t type;
    uint8_t name_length;
    char name[24];
    uint8_t reserved[3];
} editek_dirent_t;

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

static inline int editek_open(const char *absolute_path, uint32_t flags) {
    return (int)editek_syscall3(EDI_SYS_OPEN,
        (uint64_t)(uintptr_t)absolute_path, flags, 0);
}

static inline int editek_opendir(const char *absolute_path) {
    return editek_open(absolute_path, EDI_OPEN_DIRECTORY);
}

static inline int editek_readdir(int descriptor, editek_dirent_t *entry) {
    if (!entry) return -1;
    return (int)editek_syscall3(EDI_SYS_READDIR,
        (uint64_t)(uint32_t)descriptor,
        (uint64_t)(uintptr_t)entry, 0);
}

static inline int editek_mkdir(const char *absolute_path) {
    if (!absolute_path) return -1;
    return (int)editek_syscall3(EDI_SYS_MKDIR,
        (uint64_t)(uintptr_t)absolute_path, 0, 0);
}

static inline int editek_remove(const char *absolute_path) {
    if (!absolute_path) return -1;
    return (int)editek_syscall3(EDI_SYS_REMOVE,
        (uint64_t)(uintptr_t)absolute_path, 0, 0);
}

static inline int64_t editek_seek(int descriptor, uint64_t offset) {
    return editek_syscall3(EDI_SYS_SEEK,
        (uint64_t)(uint32_t)descriptor, offset, 0);
}

static inline int editek_truncate(int descriptor, uint64_t size) {
    return (int)editek_syscall3(EDI_SYS_TRUNCATE,
        (uint64_t)(uint32_t)descriptor, size, 0);
}

static inline int editek_rename(const char *old_path,
                                const char *new_path) {
    if (!old_path || !new_path) return -1;
    return (int)editek_syscall3(EDI_SYS_RENAME,
        (uint64_t)(uintptr_t)old_path,
        (uint64_t)(uintptr_t)new_path, 0);
}

static inline int editek_copy_file(const char *source_path,
                                   const char *destination_path) {
    if (!source_path || !destination_path) return -1;
    return (int)editek_syscall3(EDI_SYS_COPY_FILE,
        (uint64_t)(uintptr_t)source_path,
        (uint64_t)(uintptr_t)destination_path, 0);
}

static inline int editek_copy_file(const char *source_path,
                                   const char *destination_path) {
    if (!source_path || !destination_path) return -1;
    return (int)editek_syscall3(EDI_SYS_COPY_FILE,
        (uint64_t)(uintptr_t)source_path,
        (uint64_t)(uintptr_t)destination_path, 0);
}



static inline int64_t editek_read(int descriptor, void *buffer, size_t length) {
    if (!buffer && length) return -1;
    uint8_t *bytes = (uint8_t *)buffer;
    size_t total = 0;
    while (total < length) {
        size_t chunk = length - total;
        if (chunk > EDI_SYS_READ_MAX) chunk = EDI_SYS_READ_MAX;
        int64_t result = editek_syscall3(EDI_SYS_READ,
            (uint64_t)(uint32_t)descriptor,
            (uint64_t)(uintptr_t)(bytes + total), chunk);
        if (result < 0) return total ? (int64_t)total : result;
        if (!result) break;
        total += (size_t)result;
    }
    return (int64_t)total;
}

static inline int64_t editek_write_file(int descriptor,
                                             const void *buffer,
                                             size_t length) {
    if (!buffer && length) return -1;
    const uint8_t *bytes = (const uint8_t *)buffer;
    size_t written = 0;
    while (written < length) {
        size_t chunk = length - written;
        if (chunk > EDI_SYS_READ_MAX) chunk = EDI_SYS_READ_MAX;
        int64_t result = editek_syscall3(EDI_SYS_WRITE_FILE,
            (uint64_t)(uint32_t)descriptor,
            (uint64_t)(uintptr_t)(bytes + written), chunk);
        if (result < 0 || (size_t)result != chunk)
            return written ? (int64_t)written : -1;
        written += (size_t)result;
    }
    return (int64_t)written;
}

static inline int editek_close(int descriptor) {
    return (int)editek_syscall3(EDI_SYS_CLOSE,
        (uint64_t)(uint32_t)descriptor, 0, 0);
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
