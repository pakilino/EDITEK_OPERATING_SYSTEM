#include "idt.h"

_Static_assert(sizeof(struct editek_idt_entry) == 16u, "IDT gate must be 16 bytes");
_Static_assert(sizeof(struct editek_idtr) == 10u, "IDTR operand must be 10 bytes");

static void set_gate(struct editek_idt_entry *gate, uintptr_t address,
                     uint16_t selector) {
    gate->offset_low = (uint16_t)address;
    gate->selector = selector;
    gate->ist = 0;
    gate->attributes = EDITEK_IDT_KERNEL_INTERRUPT_GATE;
    gate->offset_mid = (uint16_t)(address >> 16);
    gate->offset_high = (uint32_t)(address >> 32);
    gate->reserved = 0;
}

int editek_idt_build(struct editek_idt_entry *table, size_t count,
                     void (*const handlers[EDITEK_EXCEPTION_VECTORS])(void),
                     uint16_t code_selector) {
    if (!table || !handlers || count != EDITEK_IDT_ENTRIES ||
        code_selector == 0 || (code_selector & 3u) != 0) return 0;

    for (size_t i = 0; i < count; ++i) {
        table[i] = (struct editek_idt_entry){0};
    }
    for (size_t i = 0; i < EDITEK_EXCEPTION_VECTORS; ++i) {
        if (!handlers[i]) return 0;
        set_gate(&table[i], (uintptr_t)handlers[i], code_selector);
    }
    return 1;
}

int editek_idt_set_ist(struct editek_idt_entry *table, size_t count,
                       unsigned vector, unsigned ist_index) {
    if (!table || count != EDITEK_IDT_ENTRIES ||
        vector >= EDITEK_EXCEPTION_VECTORS || ist_index > 7u ||
        table[vector].attributes != EDITEK_IDT_KERNEL_INTERRUPT_GATE) return 0;
    table[vector].ist = (uint8_t)ist_index;
    return 1;
}

int editek_idtr_prepare(const struct editek_idt_entry *table, size_t count,
                        struct editek_idtr *descriptor) {
    if (!table || !descriptor || count != EDITEK_IDT_ENTRIES) return 0;
    descriptor->limit = (uint16_t)(count * sizeof(*table) - 1u);
    descriptor->base = (uint64_t)(uintptr_t)table;
    return 1;
}
