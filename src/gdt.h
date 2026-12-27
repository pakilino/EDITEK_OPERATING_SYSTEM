#ifndef EDITEK_GDT_H
#define EDITEK_GDT_H

#include <stdint.h>

#define EDITEK_GDT_ENTRIES 7u
#define EDITEK_TSS_SIZE 104u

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

struct editek_gdt_state {
    uint64_t entries[EDITEK_GDT_ENTRIES];
    struct editek_tss tss;
};

/* Builds descriptor tables only. Loading GDTR/TR remains deliberately disabled. */
int editek_gdt_prepare(struct editek_gdt_state *state, uint64_t kernel_stack_top);
uint64_t editek_gdt_tss_base(const struct editek_gdt_state *state);
uint64_t editek_gdt_tss_descriptor(const struct editek_gdt_state *state, unsigned half);

#endif
