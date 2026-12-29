#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "interrupt_frame.h"

typedef struct __attribute__((packed)) {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
} test_idt_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} test_idtr_t;

extern void editek_idt_init(void);
extern void editek_apic_spurious_stub(void);

void (*editek_isr_table[32])(void);
static test_idt_entry_t *captured_idt;
static uint16_t captured_limit;

static void dummy_handler(void) {}
void editek_irq0_stub(void) {}
void editek_apic_timer_stub(void) {}
void editek_keyboard_irq1_stub(void) {}
void editek_mouse_irq12_stub(void) {}
void editek_syscall_stub(void) {}
void editek_apic_spurious_stub(void) {}

void boot_diag(const char *message) { (void)message; }
void editek_load_idt(const test_idtr_t *descriptor) {
    assert(descriptor);
    captured_idt = (test_idt_entry_t *)(uintptr_t)descriptor->base;
    captured_limit = descriptor->limit;
}
uint64_t *scheduler_on_timer(uint64_t *frame) { return frame; }
void edi_apic_eoi(void) {}
int edi_apic_timer_start(void) { return 0; }

static uint64_t gate_address(const test_idt_entry_t *entry) {
    return (uint64_t)entry->offset_low |
           ((uint64_t)entry->offset_mid << 16) |
           ((uint64_t)entry->offset_high << 32);
}

static void assert_gate(unsigned vector, uint8_t attributes,
                        uintptr_t handler_address) {
    const test_idt_entry_t *entry = &captured_idt[vector];
    assert(entry->attributes == attributes);
    /* Host tests run under the host's CS value; verify a valid non-null selector. */
    assert(entry->selector != 0u);
    assert(entry->reserved == 0u);
    assert(gate_address(entry) == (uint64_t)handler_address);
}

int main(void) {
    for (unsigned i = 0; i < 32; ++i)
        editek_isr_table[i] = dummy_handler;

    editek_idt_init();

    assert(captured_idt);
    assert(captured_limit == 4095u);
    for (unsigned i = 0; i < 32; ++i)
        assert_gate(i, 0x8E, (uintptr_t)dummy_handler);
    for (unsigned i = 0; i < 32; ++i)
        assert(captured_idt[i].ist == (i == 8u ? 1u : 0u));

    assert_gate(32, 0x8E, (uintptr_t)editek_irq0_stub);
    assert_gate(0x40, 0x8E, (uintptr_t)editek_apic_timer_stub);
    assert_gate(0x41, 0x8E, (uintptr_t)editek_keyboard_irq1_stub);
    assert_gate(0x4C, 0x8E, (uintptr_t)editek_mouse_irq12_stub);
    assert_gate(0x80, 0xEE, (uintptr_t)editek_syscall_stub);
    assert_gate(0xFF, 0x8E, (uintptr_t)editek_apic_spurious_stub);

    puts("EDITEK IDT TEST: PASS");
    return 0;
}
