#ifndef EDITEK_SYSCALL_H
#define EDITEK_SYSCALL_H
#include <stddef.h>
#include <stdint.h>
#include "process.h"
#include "interrupt_frame.h"

#define EDITEK_SYS_GETPID 0u
#define EDITEK_SYS_WRITE  1u
#define EDITEK_SYS_EXIT   2u
#define EDITEK_SYS_OPEN   3u
#define EDITEK_SYS_READ   4u
#define EDITEK_SYS_CLOSE  5u
#define EDITEK_SYS_WRITE_FILE 6u
#define EDITEK_SYS_READDIR 7u
#define EDITEK_SYS_MKDIR 8u
#define EDITEK_SYS_REMOVE 9u
#define EDITEK_SYS_SEEK 10u
#define EDITEK_SYS_TRUNCATE 11u
#define EDITEK_SYS_RENAME 12u
#define EDITEK_SYS_COPY_FILE 13u
#define EDITEK_SYS_WINDOW_CREATE 14u
#define EDITEK_SYS_WINDOW_FILL_RECT 15u
#define EDITEK_SYS_WINDOW_DRAW_TEXT 16u
#define EDITEK_SYS_WINDOW_PRESENT 17u
#define EDITEK_SYS_WINDOW_CLOSE 18u
#define EDITEK_SYS_WINDOW_POLL_EVENT 19u
#define EDITEK_SYS_CLIPBOARD_SET 20u
#define EDITEK_SYS_CLIPBOARD_GET 21u
#define EDITEK_SYS_YIELD 22u
#define EDITEK_SYS_BRK 23u
#define EDITEK_CLIPBOARD_MAX 512u
#define EDITEK_OPEN_READ  1u
#define EDITEK_OPEN_WRITE 2u
#define EDITEK_OPEN_CREATE 4u
#define EDITEK_OPEN_DIRECTORY 8u
#define EDITEK_OPEN_READ_WRITE (EDITEK_OPEN_READ | EDITEK_OPEN_WRITE)

typedef struct {
    uint32_t type;
    uint8_t name_length;
    char name[24];
    uint8_t reserved[3];
} editek_dirent_t;

typedef struct {
    uint64_t r15,r14,r13,r12,r11,r10,r9,r8;
    uint64_t rsi,rdi,rbp,rdx,rcx,rbx,rax;
    uint64_t rip,cs,rflags,rsp,ss;
} editek_syscall_frame_t;

void editek_syscall_dispatch(editek_syscall_frame_t *frame);
void editek_enter_user_mode(uint64_t entry, uint64_t user_stack) __attribute__((noreturn));
int editek_syscall_prepare_test_image(editek_process_t *process,
                                      uint64_t code_address,
                                      uint64_t stack_top);
void editek_syscall_test_reset(void);
void editek_syscall_test_require_file(int required);
void editek_syscall_test_require_create(int required);
void editek_syscall_test_require_directory(int required);
void editek_syscall_test_require_mkdir(int required);
void editek_syscall_test_require_remove(int required);
void editek_syscall_test_require_rename(int required);
void editek_syscall_test_require_copy(int required);
void editek_syscall_test_require_window(int required);
int editek_syscall_test_passed(void);
uint32_t editek_syscall_test_status(void);
#ifdef EDITEK_QEMU_STORAGE_TEST
size_t editek_syscall_test_clipboard_snapshot(uint8_t *buffer,
                                               size_t capacity);
#endif

#endif
