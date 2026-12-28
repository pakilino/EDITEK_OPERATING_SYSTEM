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
#define EDI_SYS_WINDOW_CREATE 14u
#define EDI_SYS_WINDOW_FILL_RECT 15u
#define EDI_SYS_WINDOW_DRAW_TEXT 16u
#define EDI_SYS_WINDOW_PRESENT 17u
#define EDI_SYS_WINDOW_CLOSE 18u
#define EDI_SYS_WINDOW_POLL_EVENT 19u
#define EDI_SYS_CLIPBOARD_SET 20u
#define EDI_SYS_CLIPBOARD_GET 21u
#define EDI_SYS_YIELD 22u
#define EDI_SYS_BRK 23u
#define EDI_CLIPBOARD_MAX 512u

#define EDI_WINDOW_EVENT_FOCUS 1u
#define EDI_WINDOW_EVENT_BLUR 2u
#define EDI_WINDOW_EVENT_KEY 3u
#define EDI_WINDOW_EVENT_MOUSE 4u
#define EDI_WINDOW_EVENT_CLOSE 5u
#define EDI_WINDOW_EVENT_RESIZE 6u
#define EDI_WINDOW_EVENT_TEXT 7u
#define EDI_KEY_STATE_UP 0u
#define EDI_KEY_STATE_DOWN 1u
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

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t color;
} edi_window_rect_t;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t color;
    uint32_t reserved;
    const char *text;
} edi_window_text_t;

typedef struct {
    uint32_t type;
    int32_t x;
    int32_t y;
    uint32_t key;
    uint32_t buttons;
} edi_window_event_t;

/* Window surface colors use 0x00RRGGBB. */
static inline int editek_window_create(const char *title,
                                       uint32_t width, uint32_t height) {
    if (!title) return -1;
    return (int)editek_syscall3(EDI_SYS_WINDOW_CREATE,
        (uint64_t)(uintptr_t)title, width, height);
}

static inline int editek_window_fill_rect(int handle,
                                          const edi_window_rect_t *rect) {
    if (handle <= 0 || !rect) return -1;
    return (int)editek_syscall3(EDI_SYS_WINDOW_FILL_RECT,
        (uint64_t)(uint32_t)handle, (uint64_t)(uintptr_t)rect, 0);
}

static inline int editek_window_draw_text(int handle, uint32_t x, uint32_t y,
                                          const char *text, uint32_t color) {
    if (handle <= 0 || !text) return -1;
    edi_window_text_t args = {x, y, color, 0, text};
    return (int)editek_syscall3(EDI_SYS_WINDOW_DRAW_TEXT,
        (uint64_t)(uint32_t)handle, (uint64_t)(uintptr_t)&args, 0);
}

static inline int editek_window_present(int handle) {
    if (handle <= 0) return -1;
    return (int)editek_syscall3(EDI_SYS_WINDOW_PRESENT,
        (uint64_t)(uint32_t)handle, 0, 0);
}

static inline int editek_window_close(int handle) {
    if (handle <= 0) return -1;
    return (int)editek_syscall3(EDI_SYS_WINDOW_CLOSE,
        (uint64_t)(uint32_t)handle, 0, 0);
}

/* Returns 1 for an event, 0 when the queue is empty, or -1 on error. */
static inline int editek_window_poll_event(int handle,
                                           edi_window_event_t *event) {
    if (handle <= 0 || !event) return -1;
    return (int)editek_syscall3(EDI_SYS_WINDOW_POLL_EVENT,
        (uint64_t)(uint32_t)handle, (uint64_t)(uintptr_t)event, 0);
}

/* Clipboard data is a shared, bounded byte buffer; it is not NUL-terminated. */
static inline int editek_yield(void) {
    return (int)editek_syscall3(EDI_SYS_YIELD, 0, 0, 0);
}

/* A null request queries the current break; invalid requests return (void *)-1. */
static inline void *editek_brk(void *new_break) {
    int64_t result = editek_syscall3(EDI_SYS_BRK,
        (uint64_t)(uintptr_t)new_break, 0, 0);
    return result < 0 ? (void *)(uintptr_t)-1 : (void *)(uintptr_t)result;
}

static inline void *editek_sbrk(size_t increment) {
    void *current = editek_brk(0);
    if (current == (void *)(uintptr_t)-1) return current;
    uintptr_t old_break = (uintptr_t)current;
    if (increment > UINTPTR_MAX - old_break) return (void *)(uintptr_t)-1;
    void *next = editek_brk((void *)(old_break + increment));
    if (next == (void *)(uintptr_t)-1) return next;
    return (void *)old_break;
}

static inline int64_t editek_clipboard_set(const void *data, size_t length) {
    if ((!data && length) || length > EDI_CLIPBOARD_MAX) return -1;
    return editek_syscall3(EDI_SYS_CLIPBOARD_SET,
        (uint64_t)(uintptr_t)data, length, 0);
}

static inline int64_t editek_clipboard_get(void *buffer, size_t capacity) {
    if (!buffer && capacity) return -1;
    if (capacity > EDI_CLIPBOARD_MAX) capacity = EDI_CLIPBOARD_MAX;
    return editek_syscall3(EDI_SYS_CLIPBOARD_GET,
        (uint64_t)(uintptr_t)buffer, capacity, 0);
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
