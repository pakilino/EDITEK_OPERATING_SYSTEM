#include "interrupt_frame.h"
#include <stddef.h>

_Static_assert(offsetof(editek_irq_frame_t, r15) == 0, "IRQ r15 offset");
_Static_assert(offsetof(editek_irq_frame_t, rax) == 112, "IRQ rax offset");
_Static_assert(offsetof(editek_irq_frame_t, rip) == 120, "IRQ RIP offset");
_Static_assert(offsetof(editek_irq_frame_t, cs) == 128, "IRQ CS offset");
_Static_assert(offsetof(editek_irq_frame_t, rflags) == 136, "IRQ RFLAGS offset");
_Static_assert(offsetof(editek_irq_frame_t, rsp) == 144, "IRQ RSP offset");
_Static_assert(offsetof(editek_irq_frame_t, ss) == 152, "IRQ SS offset");
_Static_assert(offsetof(editek_exception_frame_t, vector) == 120, "Exception vector offset");
_Static_assert(offsetof(editek_exception_frame_t, rip) == 136, "Exception RIP offset");
int main(void) { return 0; }
