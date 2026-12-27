#include <assert.h>
#include <stdint.h>
#include "gdt.h"

int main(void) {
    struct editek_gdt_state state;
    assert(!editek_gdt_prepare(0, 0x1000));
    assert(!editek_gdt_prepare(&state, 0));
    assert(editek_gdt_prepare(&state, 0x12345000ULL));

    assert(state.entries[0] == 0);
    assert(state.entries[1] == 0x00AF9A000000FFFFULL);
    assert(state.entries[2] == 0x00CF92000000FFFFULL);
    assert(state.entries[3] == 0x00CFF2000000FFFFULL);
    assert(state.entries[4] == 0x00AFFA000000FFFFULL);
    assert(state.tss.rsp0 == 0x12345000ULL);
    assert(state.tss.iomap_base == EDITEK_TSS_SIZE);
    assert(editek_gdt_tss_base(&state) == (uint64_t)(uintptr_t)&state.tss);
    assert(((state.entries[5] >> 40) & 0xFFu) == 0x89u);
    assert((state.entries[5] & 0xFFFFu) == EDITEK_TSS_SIZE - 1u);
    assert(editek_gdt_tss_descriptor(&state, 0) == state.entries[5]);
    assert(editek_gdt_tss_descriptor(&state, 1) == state.entries[6]);
    assert(editek_gdt_tss_descriptor(&state, 2) == 0);
    return 0;
}
