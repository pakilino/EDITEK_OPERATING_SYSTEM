#ifndef EDITEK_IDT_H
#define EDITEK_IDT_H

#include <stddef.h>
#include <stdint.h>

#define EDITEK_IDT_ENTRIES 256u
#define EDITEK_EXCEPTION_VECTORS 32u
#define EDITEK_IDT_KERNEL_INTERRUPT_GATE 0x8Eu

struct __attribute__((packed)) editek_idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
};

struct __attribute__((packed)) editek_idtr {
    uint16_t limit;
    uint64_t base;
};

int editek_idt_build(struct editek_idt_entry *table, size_t count,
                     void (*const handlers[EDITEK_EXCEPTION_VECTORS])(void),
                     uint16_t code_selector);
int editek_idt_set_ist(struct editek_idt_entry *table, size_t count, unsigned vector, unsigned ist_index);
int editek_idtr_prepare(const struct editek_idt_entry *table, size_t count,
                        struct editek_idtr *descriptor);

#endif
