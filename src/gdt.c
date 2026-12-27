#include "gdt.h"

#define GDT_TSS_INDEX 5u
#define GDT_TSS_LIMIT (EDITEK_TSS_SIZE - 1u)

_Static_assert(sizeof(struct editek_tss) == EDITEK_TSS_SIZE, "TSS must be 104 bytes");
_Static_assert(sizeof(struct editek_gdt_pointer) == 10u, "GDTR operand must be 10 bytes");

static uint64_t tss_descriptor_low(uint64_t base) {
    const uint64_t limit = GDT_TSS_LIMIT;
    return (limit & 0xFFFFu) |
           ((base & 0xFFFFFFu) << 16) |
           (0x89ULL << 40) |
           (((limit >> 16) & 0x0Fu) << 48) |
           (((base >> 24) & 0xFFu) << 56);
}

int editek_gdt_prepare(struct editek_gdt_state *state, uint64_t kernel_stack_top) {
    if (!state || kernel_stack_top == 0) return 0;

    for (unsigned i = 0; i < EDITEK_GDT_ENTRIES; ++i) state->entries[i] = 0;
    state->entries[1] = 0x00AF9A000000FFFFULL;
    state->entries[2] = 0x00CF92000000FFFFULL;
    state->entries[3] = 0x00CFF2000000FFFFULL;
    state->entries[4] = 0x00AFFA000000FFFFULL;

    state->tss = (struct editek_tss){0};
    state->tss.rsp0 = kernel_stack_top;
    state->tss.iomap_base = EDITEK_TSS_SIZE;

    uint64_t base = (uint64_t)(uintptr_t)&state->tss;
    state->entries[GDT_TSS_INDEX] = tss_descriptor_low(base);
    state->entries[GDT_TSS_INDEX + 1u] = base >> 32;
    return 1;
}

int editek_gdt_pointer_prepare(const struct editek_gdt_state *state,
                               struct editek_gdt_pointer *pointer) {
    if (!state || !pointer) return 0;
    pointer->limit = (uint16_t)(sizeof(state->entries) - 1u);
    pointer->base = (uint64_t)(uintptr_t)&state->entries[0];
    return 1;
}

int editek_gdt_set_ist(struct editek_gdt_state *state, unsigned ist_index, uint64_t stack_top) {
    if (!state || ist_index < 1u || ist_index > 7u || stack_top == 0u ||
        (stack_top & 0x7u) != 0u) return 0;
    switch (ist_index) {
        case 1u: state->tss.ist1 = stack_top; break;
        case 2u: state->tss.ist2 = stack_top; break;
        case 3u: state->tss.ist3 = stack_top; break;
        case 4u: state->tss.ist4 = stack_top; break;
        case 5u: state->tss.ist5 = stack_top; break;
        case 6u: state->tss.ist6 = stack_top; break;
        case 7u: state->tss.ist7 = stack_top; break;
        default: return 0;
    }
    return 1;
}

uint64_t editek_gdt_tss_base(const struct editek_gdt_state *state) {
    if (!state) return 0;
    uint64_t low = state->entries[GDT_TSS_INDEX];
    uint64_t high = state->entries[GDT_TSS_INDEX + 1u];
    return ((low >> 16) & 0xFFFFFFu) |
           (((low >> 56) & 0xFFu) << 24) |
           ((high & 0xFFFFFFFFu) << 32);
}

uint64_t editek_gdt_tss_descriptor(const struct editek_gdt_state *state, unsigned half) {
    if (!state || half > 1u) return 0;
    return state->entries[GDT_TSS_INDEX + half];
}
