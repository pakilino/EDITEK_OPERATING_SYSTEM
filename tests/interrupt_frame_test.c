#include "interrupt_frame.h"
#include <stddef.h>

#define ASSERT_IRQ_OFFSET(member, expected) \
    _Static_assert(offsetof(editek_irq_frame_t, member) == (expected), \
                   "IRQ frame " #member " offset")
ASSERT_IRQ_OFFSET(r15, 0);
ASSERT_IRQ_OFFSET(r14, 8);
ASSERT_IRQ_OFFSET(r13, 16);
ASSERT_IRQ_OFFSET(r12, 24);
ASSERT_IRQ_OFFSET(r11, 32);
ASSERT_IRQ_OFFSET(r10, 40);
ASSERT_IRQ_OFFSET(r9, 48);
ASSERT_IRQ_OFFSET(r8, 56);
ASSERT_IRQ_OFFSET(rsi, 64);
ASSERT_IRQ_OFFSET(rdi, 72);
ASSERT_IRQ_OFFSET(rbp, 80);
ASSERT_IRQ_OFFSET(rdx, 88);
ASSERT_IRQ_OFFSET(rcx, 96);
ASSERT_IRQ_OFFSET(rbx, 104);
ASSERT_IRQ_OFFSET(rax, 112);
ASSERT_IRQ_OFFSET(rip, 120);
ASSERT_IRQ_OFFSET(cs, 128);
ASSERT_IRQ_OFFSET(rflags, 136);
ASSERT_IRQ_OFFSET(rsp, 144);
ASSERT_IRQ_OFFSET(ss, 152);
_Static_assert(sizeof(editek_irq_frame_t) == 160, "IRQ frame layout size");

#define ASSERT_EXCEPTION_OFFSET(member, expected) \
    _Static_assert(offsetof(editek_exception_frame_t, member) == (expected), \
                   "exception frame " #member " offset")
ASSERT_EXCEPTION_OFFSET(r15, 0);
ASSERT_EXCEPTION_OFFSET(r14, 8);
ASSERT_EXCEPTION_OFFSET(r13, 16);
ASSERT_EXCEPTION_OFFSET(r12, 24);
ASSERT_EXCEPTION_OFFSET(r11, 32);
ASSERT_EXCEPTION_OFFSET(r10, 40);
ASSERT_EXCEPTION_OFFSET(r9, 48);
ASSERT_EXCEPTION_OFFSET(r8, 56);
ASSERT_EXCEPTION_OFFSET(rsi, 64);
ASSERT_EXCEPTION_OFFSET(rdi, 72);
ASSERT_EXCEPTION_OFFSET(rbp, 80);
ASSERT_EXCEPTION_OFFSET(rdx, 88);
ASSERT_EXCEPTION_OFFSET(rcx, 96);
ASSERT_EXCEPTION_OFFSET(rbx, 104);
ASSERT_EXCEPTION_OFFSET(rax, 112);
ASSERT_EXCEPTION_OFFSET(vector, 120);
ASSERT_EXCEPTION_OFFSET(error_code, 128);
ASSERT_EXCEPTION_OFFSET(rip, 136);
ASSERT_EXCEPTION_OFFSET(cs, 144);
ASSERT_EXCEPTION_OFFSET(rflags, 152);
_Static_assert(sizeof(editek_exception_frame_t) == 160,
               "exception frame layout size");

int main(void) { return 0; }
