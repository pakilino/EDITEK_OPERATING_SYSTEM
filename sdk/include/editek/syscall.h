#ifndef EDITEK_SDK_SYSCALL_H
#define EDITEK_SDK_SYSCALL_H

#include <stddef.h>
#include <stdint.h>

#define EDI_SYS_GETPID 0u
#define EDI_SYS_WRITE  1u
#define EDI_SYS_EXIT   2u
#define EDI_SYS_YIELD  3u
#define EDI_SYS_WRITE_MAX 128u
#define EDI_SYS_WINDOW_CREATE 4u
#define EDI_SYS_WINDOW_FILL_RECT 5u
#define EDI_SYS_WINDOW_DRAW_TEXT 6u
#define EDI_SYS_WINDOW_PRESENT 7u
#define EDI_SYS_WINDOW_CLOSE 8u
#define EDI_SYS_WINDOW_POLL_EVENT 9u
#define EDI_SYS_FILE_READ 10u
#define EDI_SYS_FILE_WRITE 11u
#define EDI_SYS_FILE_DELETE 12u
#define EDI_SYS_FILE_IO_MAX 512u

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

static inline int64_t editek_yield(void) {
    return editek_syscall0(EDI_SYS_YIELD);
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
    uint32_t code;
    int32_t x;
    int32_t y;
    uint32_t buttons;
} edi_window_event_t;

#define EDI_WINDOW_EVENT_KEY_DOWN 1u
#define EDI_WINDOW_EVENT_KEY_UP 2u
#define EDI_WINDOW_EVENT_MOUSE_MOVE 3u
#define EDI_WINDOW_EVENT_MOUSE_BUTTON 4u
#define EDI_WINDOW_EVENT_CLOSE_REQUEST 5u

/* Native process-owned window surfaces; colors use 0x00RRGGBB. */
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

static inline int editek_window_poll_event(int handle,
                                              edi_window_event_t *event) {
    if (handle <= 0 || !event) return -1;
    return (int)editek_syscall3(EDI_SYS_WINDOW_POLL_EVENT,
        (uint64_t)(uint32_t)handle, (uint64_t)(uintptr_t)event, 0);
}

static inline int editek_window_close(int handle) {
    if (handle <= 0) return -1;
    return (int)editek_syscall3(EDI_SYS_WINDOW_CLOSE,
        (uint64_t)(uint32_t)handle, 0, 0);
}

static inline __attribute__((noreturn)) void editek_exit(int code) {
    (void)editek_syscall1(EDI_SYS_EXIT, (uint64_t)(int64_t)code);
    for (;;) __asm__ volatile("pause");
}

#endif
