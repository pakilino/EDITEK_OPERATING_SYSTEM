#include "gdt.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
    struct editek_gdt_state state;
    struct editek_gdt_pointer pointer;

    assert(!editek_gdt_prepare(0, 0x1000));
    assert(!editek_gdt_prepare(&state, 0));
    assert(editek_gdt_prepare(&state, 0x12345000));
    assert(((uintptr_t)&state & 15u) == 0u);
    assert(state.tss.rsp0 == 0x12345000);
    assert(state.tss.iomap_base == EDITEK_TSS_SIZE);
    assert(!editek_gdt_set_ist(0, 1, 0x2000));
    assert(!editek_gdt_set_ist(&state, 0, 0x2000));
    assert(!editek_gdt_set_ist(&state, 8, 0x2000));
    assert(!editek_gdt_set_ist(&state, 1, 0x2001));
    assert(editek_gdt_set_ist(&state, 1, 0x2000));
    assert(editek_gdt_set_ist(&state, 2, 0x3000));
    assert(editek_gdt_set_ist(&state, 3, 0x4000));
    assert(state.tss.ist1 == 0x2000);
    assert(state.tss.ist2 == 0x3000);
    assert(state.tss.ist3 == 0x4000);
    assert(editek_gdt_tss_base(&state) == (uint64_t)(uintptr_t)&state.tss);
    assert((editek_gdt_tss_descriptor(&state, 0) >> 40 & 0xFFu) == 0x89u);
    assert(editek_gdt_tss_descriptor(&state, 1) ==
           ((uint64_t)(uintptr_t)&state.tss >> 32));
    assert(!editek_gdt_pointer_prepare(0, &pointer));
    assert(!editek_gdt_pointer_prepare(&state, 0));
    assert(editek_gdt_pointer_prepare(&state, &pointer));
    assert(pointer.limit == sizeof(state.entries) - 1u);
    assert(pointer.base == (uint64_t)(uintptr_t)&state.entries[0]);
    puts("GDT/TSS descriptor and GDTR preparation tests passed");
    return 0;
}
