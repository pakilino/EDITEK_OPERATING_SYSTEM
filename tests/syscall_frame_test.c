#include "syscall.h"
#include <stddef.h>

#define ASSERT_OFFSET(member, expected) \
    _Static_assert(offsetof(editek_syscall_frame_t, member) == (expected), \
                   "syscall frame " #member " offset")
ASSERT_OFFSET(r15, 0);
ASSERT_OFFSET(r14, 8);
ASSERT_OFFSET(r13, 16);
ASSERT_OFFSET(r12, 24);
ASSERT_OFFSET(r11, 32);
ASSERT_OFFSET(r10, 40);
ASSERT_OFFSET(r9, 48);
ASSERT_OFFSET(r8, 56);
ASSERT_OFFSET(rsi, 64);
ASSERT_OFFSET(rdi, 72);
ASSERT_OFFSET(rbp, 80);
ASSERT_OFFSET(rdx, 88);
ASSERT_OFFSET(rcx, 96);
ASSERT_OFFSET(rbx, 104);
ASSERT_OFFSET(rax, 112);
ASSERT_OFFSET(rip, 120);
ASSERT_OFFSET(cs, 128);
ASSERT_OFFSET(rflags, 136);
ASSERT_OFFSET(rsp, 144);
ASSERT_OFFSET(ss, 152);
_Static_assert(sizeof(editek_syscall_frame_t) == 160,
               "syscall frame size must match syscall_entry.S stack image");

int main(void) { return 0; }
