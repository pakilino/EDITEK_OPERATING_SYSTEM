#ifndef EDITEK_SYSCALL_H
#define EDITEK_SYSCALL_H
#include <stdint.h>
#include "process.h"
#include "interrupt_frame.h"

#define EDITEK_SYS_GETPID 0u
#define EDITEK_SYS_WRITE  1u
#define EDITEK_SYS_EXIT   2u /* terminate the process when its last thread exits */
#define EDITEK_SYS_YIELD  3u /* cooperatively yield to another ready thread */
#define EDITEK_SYS_WINDOW_CREATE 4u
#define EDITEK_SYS_WINDOW_FILL_RECT 5u
#define EDITEK_SYS_WINDOW_DRAW_TEXT 6u
#define EDITEK_SYS_WINDOW_PRESENT 7u
#define EDITEK_SYS_WINDOW_CLOSE 8u
#define EDITEK_SYS_WINDOW_POLL_EVENT 9u
#define EDITEK_SYS_FILE_READ 10u
#define EDITEK_SYS_FILE_WRITE 11u
#define EDITEK_SYS_FILE_DELETE 12u
#define EDITEK_SYS_FILE_LIST 13u
#define EDITEK_SYS_BRK 14u
#define EDITEK_SYS_CLIPBOARD_SET 15u
#define EDITEK_SYS_CLIPBOARD_GET 16u
#define EDITEK_CLIPBOARD_MAX 512u
#define EDITEK_SYS_FILE_LIST_MAX 64u
#define EDITEK_SYS_FILE_IO_MAX 512u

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
void editek_syscall_test_require_window(int required);
int editek_syscall_test_passed(void);

#endif
