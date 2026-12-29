#include "gdt.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} test_gdtr_t;

static test_gdtr_t captured_gdtr;
static unsigned load_count;

/* Capture the descriptor instead of executing privileged LGDT/LTR. */
void editek_load_gdt(const void *descriptor) {
    const test_gdtr_t *gdtr = (const test_gdtr_t *)descriptor;
    assert(gdtr);
    captured_gdtr = *gdtr;
    ++load_count;
}

static uint64_t tss_base_from_descriptor(uint64_t low, uint64_t high) {
    return ((low >> 16) & 0xFFFFFFULL) |
           (((low >> 56) & 0xFFULL) << 24) |
           (high << 32);
}

int main(void) {
    assert(editek_tss_kernel_stack() == 0);
    assert(editek_gdt_init());
    assert(load_count == 1);
    assert(captured_gdtr.limit == (7u * sizeof(uint64_t)) - 1u);
    assert(captured_gdtr.base != 0);
    assert((captured_gdtr.base & 0xFu) == 0);

    const uint64_t *gdt = (const uint64_t *)(uintptr_t)captured_gdtr.base;
    assert(gdt[0] == 0);
    assert(gdt[1] == 0x00AF9A000000FFFFULL);
    assert(gdt[2] == 0x00CF92000000FFFFULL);
    assert(gdt[3] == 0x00CFF2000000FFFFULL);
    assert(gdt[4] == 0x00AFFA000000FFFFULL);

    uint64_t tss_low = gdt[5];
    uint64_t tss_high = gdt[6];
    uint32_t tss_limit = (uint32_t)(tss_low & 0xFFFFu) |
                         (uint32_t)(((tss_low >> 48) & 0xFu) << 16);
    assert(tss_limit == 103u);
    assert(((tss_low >> 40) & 0xFFu) == 0x89u);
    uint64_t tss_base = tss_base_from_descriptor(tss_low, tss_high);
    assert(tss_base != 0);
    assert((tss_base & 0xFu) == 0);
    const uint16_t *iomap_base = (const uint16_t *)(uintptr_t)(tss_base + 102u);
    assert(*iomap_base == 104u);
    const uint64_t *ist1 = (const uint64_t *)(uintptr_t)(tss_base + 36u);
    assert(*ist1 != 0);
    assert((*ist1 & 0xFu) == 0);
    assert(((*ist1 >> 48) == 0) || ((*ist1 >> 48) == 0xFFFFu));

    assert(editek_tss_kernel_stack() == 0);
    assert(!editek_tss_set_kernel_stack(0));
    assert(!editek_tss_set_kernel_stack(0x1001));
    assert(!editek_tss_set_kernel_stack(0x0001000000000000ULL));
    assert(!editek_tss_set_kernel_stack(0x0000800000000000ULL));
    assert(editek_tss_set_kernel_stack(0x0000000000100000ULL));
    assert(editek_tss_kernel_stack() == 0x0000000000100000ULL);
    /* Rejected updates must not destroy the last valid privilege stack. */
    assert(!editek_tss_set_kernel_stack(0x0000000000100001ULL));
    assert(editek_tss_kernel_stack() == 0x0000000000100000ULL);
    assert(!editek_tss_set_kernel_stack(0x0000800000000000ULL));
    assert(editek_tss_kernel_stack() == 0x0000000000100000ULL);
    assert(editek_tss_set_kernel_stack(0xFFFF800000001000ULL));
    assert(editek_tss_kernel_stack() == 0xFFFF800000001000ULL);
    assert(!editek_tss_set_kernel_stack(0xFFFF800000001008ULL));
    assert(editek_tss_kernel_stack() == 0xFFFF800000001000ULL);

    puts("EDITEK GDT/TSS TEST: PASS");
    return 0;
}
