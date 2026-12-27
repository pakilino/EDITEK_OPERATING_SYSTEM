#include "idt.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#define HANDLER(n) static void handler_##n(void) {}
HANDLER(0) HANDLER(1) HANDLER(2) HANDLER(3)
HANDLER(4) HANDLER(5) HANDLER(6) HANDLER(7)
HANDLER(8) HANDLER(9) HANDLER(10) HANDLER(11)
HANDLER(12) HANDLER(13) HANDLER(14) HANDLER(15)
HANDLER(16) HANDLER(17) HANDLER(18) HANDLER(19)
HANDLER(20) HANDLER(21) HANDLER(22) HANDLER(23)
HANDLER(24) HANDLER(25) HANDLER(26) HANDLER(27)
HANDLER(28) HANDLER(29) HANDLER(30) HANDLER(31)

int main(void) {
    struct editek_idt_entry table[EDITEK_IDT_ENTRIES];
    struct editek_idtr descriptor;
    void (*handlers[EDITEK_EXCEPTION_VECTORS])(void) = {
        handler_0,handler_1,handler_2,handler_3,handler_4,handler_5,handler_6,handler_7,
        handler_8,handler_9,handler_10,handler_11,handler_12,handler_13,handler_14,handler_15,
        handler_16,handler_17,handler_18,handler_19,handler_20,handler_21,handler_22,handler_23,
        handler_24,handler_25,handler_26,handler_27,handler_28,handler_29,handler_30,handler_31
    };

    assert(!editek_idt_build(0, EDITEK_IDT_ENTRIES, handlers, 0x08));
    assert(!editek_idt_build(table, EDITEK_IDT_ENTRIES, handlers, 0));
    assert(!editek_idt_build(table, EDITEK_IDT_ENTRIES - 1, handlers, 0x08));
    assert(editek_idt_build(table, EDITEK_IDT_ENTRIES, handlers, 0x08));

    for (unsigned i = 0; i < EDITEK_EXCEPTION_VECTORS; ++i) {
        uintptr_t address = (uintptr_t)handlers[i];
        uint64_t decoded = (uint64_t)table[i].offset_low |
                           ((uint64_t)table[i].offset_mid << 16) |
                           ((uint64_t)table[i].offset_high << 32);
        assert(decoded == (uint64_t)address);
        assert(table[i].selector == 0x08);
        assert(table[i].attributes == EDITEK_IDT_KERNEL_INTERRUPT_GATE);
        assert(table[i].ist == 0);
        assert(table[i].reserved == 0);
    }
    for (unsigned i = EDITEK_EXCEPTION_VECTORS; i < EDITEK_IDT_ENTRIES; ++i)
        assert(table[i].attributes == 0);

    assert(!editek_idt_set_ist(0, EDITEK_IDT_ENTRIES, 8, 1));
    assert(!editek_idt_set_ist(table, EDITEK_IDT_ENTRIES, 32, 1));
    assert(!editek_idt_set_ist(table, EDITEK_IDT_ENTRIES, 8, 8));
    assert(editek_idt_set_ist(table, EDITEK_IDT_ENTRIES, 8, 1));
    assert(editek_idt_set_ist(table, EDITEK_IDT_ENTRIES, 2, 2));
    assert(editek_idt_set_ist(table, EDITEK_IDT_ENTRIES, 18, 3));
    assert(table[8].ist == 1 && table[2].ist == 2 && table[18].ist == 3);

    assert(!editek_idtr_prepare(0, EDITEK_IDT_ENTRIES, &descriptor));
    assert(editek_idtr_prepare(table, EDITEK_IDT_ENTRIES, &descriptor));
    assert(descriptor.limit == sizeof(table) - 1u);
    assert(descriptor.base == (uint64_t)(uintptr_t)table);
    puts("IDT gate and IDTR preparation tests passed");
    return 0;
}
