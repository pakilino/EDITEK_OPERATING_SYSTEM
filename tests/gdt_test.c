#include "gdt.h"
#include <assert.h>
#include <stdint.h>

/* The host test validates TSS stack policy without executing privileged LGDT/LTR. */
void editek_load_gdt(const void *descriptor) { (void)descriptor; }

int main(void) {
    assert(editek_tss_kernel_stack() == 0);
    assert(!editek_tss_set_kernel_stack(0));
    assert(!editek_tss_set_kernel_stack(0x1001));
    assert(!editek_tss_set_kernel_stack(0x0001000000000000ULL));
    assert(!editek_tss_set_kernel_stack(0x0000800000000000ULL));
    assert(editek_tss_set_kernel_stack(0x0000000000100000ULL));
    assert(editek_tss_kernel_stack() == 0x0000000000100000ULL);
    assert(editek_tss_set_kernel_stack(0xFFFF800000001000ULL));
    assert(editek_tss_kernel_stack() == 0xFFFF800000001000ULL);
    return 0;
}
