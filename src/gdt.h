#ifndef EDITEK_GDT_H
#define EDITEK_GDT_H

#include <stdint.h>

#define EDITEK_GDT_ENTRIES 7u
#define EDITEK_TSS_SIZE 104u
#define EDITEK_GDT_KERNEL_CODE_SELECTOR 0x08u
#define EDITEK_GDT_KERNEL_DATA_SELECTOR 0x10u
#define EDITEK_GDT_TSS_SELECTOR 0x28u

struct __attribute__((packed)) editek_tss {
    uint32_t reserved0;
    uint64_t rsp0, rsp1, rsp2;
    uint64_t reserved1;
    uint64_t ist1, ist2, ist3, ist4, ist5, ist6, ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
};

struct __attribute__((packed)) editek_gdt_pointer {
    uint16_t limit;
    uint64_t base;
};

struct __attribute__((aligned(16))) editek_gdt_state {
    uint64_t entries[EDITEK_GDT_ENTRIES];
    struct editek_tss tss;
};

/* Prepare descriptor data without changing the CPU's active tables. */
int editek_gdt_prepare(struct editek_gdt_state *state, uint64_t kernel_stack_top);
int editek_gdt_pointer_prepare(const struct editek_gdt_state *state,
                               struct editek_gdt_pointer *pointer);

/* Privileged: call only after the state and its stack are valid and mapped. */
void editek_gdt_load(const struct editek_gdt_pointer *pointer);

int editek_gdt_set_ist(struct editek_gdt_state *state, unsigned ist_index, uint64_t stack_top);

uint64_t editek_gdt_tss_base(const struct editek_gdt_state *state);
uint64_t editek_gdt_tss_descriptor(const struct editek_gdt_state *state, unsigned half);

#endif
