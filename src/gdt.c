#include "gdt.h"
#include <stddef.h>
#include <stdint.h>

typedef struct __attribute__((packed)) {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} tss64_t;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} gdtr_t;

_Static_assert(sizeof(tss64_t) == 104, "x86-64 TSS must be 104 bytes");
_Static_assert(offsetof(tss64_t, rsp0) == 4, "TSS RSP0 offset mismatch");
_Static_assert(offsetof(tss64_t, ist1) == 36, "TSS IST1 offset mismatch");
_Static_assert(offsetof(tss64_t, iomap_base) == 102, "TSS I/O map offset mismatch");

#define EDITEK_DOUBLE_FAULT_STACK_SIZE 4096u
static uint8_t double_fault_stack[EDITEK_DOUBLE_FAULT_STACK_SIZE]
    __attribute__((aligned(16)));
static uint64_t gdt[7] __attribute__((aligned(16)));
static tss64_t tss __attribute__((aligned(16)));
extern void editek_load_gdt(const gdtr_t *gdtr);

static int canonical_address(uint64_t address) {
    uint64_t upper = address >> 48;
    return ((address >> 47) & 1u) ? upper == 0xFFFFu : upper == 0;
}

int editek_tss_set_kernel_stack(uint64_t stack_top) {
    if (!stack_top || (stack_top & 0xFu) || !canonical_address(stack_top))
        return 0;
    tss.rsp0 = stack_top;
    return 1;
}

uint64_t editek_tss_kernel_stack(void) {
    return tss.rsp0;
}

int editek_gdt_init(void) {
    /* Flat 64-bit kernel/user segments. Long-mode data descriptors ignore
       the legacy base/limit fields, but retain the conventional flat values. */
    gdt[0] = 0;
    gdt[1] = 0x00AF9A000000FFFFULL; /* ring 0, executable, long mode */
    gdt[2] = 0x00CF92000000FFFFULL; /* ring 0 data */
    gdt[3] = 0x00CFF2000000FFFFULL; /* ring 3 data */
    gdt[4] = 0x00AFFA000000FFFFULL; /* ring 3, executable, long mode */

    tss = (tss64_t){0};
    tss.ist1 = (uint64_t)(uintptr_t)(double_fault_stack +
                                      sizeof(double_fault_stack));
    tss.iomap_base = (uint16_t)sizeof(tss);

    uint64_t base = (uint64_t)(uintptr_t)&tss;
    uint32_t limit = (uint32_t)sizeof(tss) - 1u;
    gdt[5] = ((uint64_t)(limit & 0xFFFFu)) |
             ((base & 0xFFFFFFu) << 16) |
             (0x89ULL << 40) |
             ((uint64_t)((limit >> 16) & 0xFu) << 48) |
             (((base >> 24) & 0xFFu) << 56);
    gdt[6] = base >> 32;

    gdtr_t descriptor = {
        .limit = (uint16_t)(sizeof(gdt) - 1u),
        .base = (uint64_t)(uintptr_t)gdt
    };
    editek_load_gdt(&descriptor);
    return 1;
}
