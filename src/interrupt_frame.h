#ifndef EDITEK_INTERRUPT_FRAME_H
#define EDITEK_INTERRUPT_FRAME_H

#include <stdint.h>

/* Stack image produced by interrupt_stubs.S after saving general registers.
 * The CPU-saved tail differs for same-privilege and privilege-changing entry;
 * RSP/SS are present only when the interrupted context was at a lower CPL.
 */
typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t rip, cs, rflags;
    uint64_t rsp, ss; /* valid only when the interrupt crossed privilege levels */
} editek_irq_frame_t;

typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags;
} editek_exception_frame_t;

#endif
