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
#define EDI_SYS_FILE_LIST 13u
#define EDI_SYS_BRK 14u
#define EDI_SYS_CLIPBOARD_SET 15u
#define EDI_SYS_CLIPBOARD_GET 16u
#define EDI_CLIPBOARD_MAX 512u
#define EDI_SYS_FILE_IO_MAX 512u
#define EDI_SYS_FILE_NAME_MAX 24u
#define EDI_SYS_FILE_LIST_MAX 64u

typedef struct {
    char name[EDI_SYS_FILE_NAME_MAX + 1u];
    uint64_t size;
} edi_file_entry_t;

#define EDI_KEY_MOD_SHIFT 1u
#define EDI_KEY_MOD_CTRL 2u
#define EDI_KEY_MOD_ALT 4u
#define EDI_KEY_MOD_CAPS_LOCK 8u

/* Convert a set-1 make/break event code to a basic US-layout ASCII byte.
 * Bit 8 marks an E0-prefixed key. Key-up events should not be translated. */
static inline char editek_keycode_to_ascii(uint32_t keycode,
                                           uint32_t modifiers) {
    if (keycode & 0x100u) return 0;
    uint8_t scancode = (uint8_t)keycode;
    if (scancode >= 0x02u && scancode <= 0x0Bu) {
        static const char plain[] = "1234567890";
        static const char shifted[] = "!@#$%^&*()";
        uint32_t index = scancode - 0x02u;
        return (modifiers & EDI_KEY_MOD_SHIFT) ? shifted[index] : plain[index];
    }

    char letter = 0;
    switch (scancode) {
        case 0x1Eu: letter = 'a'; break;
        case 0x30u: letter = 'b'; break;
        case 0x2Eu: letter = 'c'; break;
        case 0x20u: letter = 'd'; break;
        case 0x12u: letter = 'e'; break;
        case 0x21u: letter = 'f'; break;
        case 0x22u: letter = 'g'; break;
        case 0x23u: letter = 'h'; break;
        case 0x17u: letter = 'i'; break;
        case 0x24u: letter = 'j'; break;
        case 0x25u: letter = 'k'; break;
        case 0x26u: letter = 'l'; break;
        case 0x32u: letter = 'm'; break;
        case 0x31u: letter = 'n'; break;
        case 0x18u: letter = 'o'; break;
        case 0x19u: letter = 'p'; break;
        case 0x10u: letter = 'q'; break;
        case 0x13u: letter = 'r'; break;
        case 0x1Fu: letter = 's'; break;
        case 0x14u: letter = 't'; break;
        case 0x16u: letter = 'u'; break;
        case 0x2Fu: letter = 'v'; break;
        case 0x11u: letter = 'w'; break;
        case 0x2Du: letter = 'x'; break;
        case 0x15u: letter = 'y'; break;
        case 0x2Cu: letter = 'z'; break;
        default: break;
    }
    if (letter) {
        if (modifiers & EDI_KEY_MOD_CTRL)
            return (char)(letter - 'a' + 1);
        if (!!(modifiers & EDI_KEY_MOD_SHIFT) !=
            !!(modifiers & EDI_KEY_MOD_CAPS_LOCK))
            return (char)(letter - 'a' + 'A');
        return letter;
    }

    int shift = (modifiers & EDI_KEY_MOD_SHIFT) != 0;
    switch (scancode) {
        case 0x0Cu: return shift ? '_' : '-';
        case 0x0Du: return shift ? '+' : '=';
        case 0x0Eu: return '\b';
        case 0x0Fu: return '\t';
        case 0x1Au: return shift ? '{' : '[';
        case 0x1Bu: return shift ? '}' : ']';
        case 0x1Cu: return '\n';
        case 0x27u: return shift ? ':' : ';';
        case 0x28u: return shift ? '"' : '\'';
        case 0x29u: return shift ? '~' : '`';
        case 0x2Bu: return shift ? '|' : '\\';
        case 0x33u: return shift ? '<' : ',';
        case 0x34u: return shift ? '>' : '.';
        case 0x35u: return shift ? '?' : '/';
        case 0x39u: return ' ';
        default: return 0;
    }
}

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

/* Query or adjust the process heap break. Invalid requests return (void *)-1. */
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

/* List regular files in this application's private data directory. */
static inline int64_t editek_file_list(edi_file_entry_t *entries,
                                       size_t capacity) {
    if (!entries || !capacity || capacity > EDI_SYS_FILE_LIST_MAX) return -1;
    return editek_syscall2(EDI_SYS_FILE_LIST,
        (uint64_t)(uintptr_t)entries, (uint64_t)capacity);
}

/* The global system clipboard is limited to 512 bytes and permission-gated. */
static inline int64_t editek_clipboard_set(const void *data, size_t length) {
    if ((!data && length) || length > EDI_CLIPBOARD_MAX) return -1;
    return editek_syscall2(EDI_SYS_CLIPBOARD_SET,
        (uint64_t)(uintptr_t)data, (uint64_t)length);
}

static inline int64_t editek_clipboard_get(void *buffer, size_t capacity) {
    if ((!buffer && capacity) || capacity > EDI_CLIPBOARD_MAX) return -1;
    return editek_syscall2(EDI_SYS_CLIPBOARD_GET,
        (uint64_t)(uintptr_t)buffer, (uint64_t)capacity);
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
    uint32_t modifiers;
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
