#include <stdint.h>
#include <stddef.h>
#include "interrupt_frame.h"
#include "apic.h"

extern void boot_diag(const char *s);

typedef struct __attribute__((packed)) {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
} idt_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint64_t base;
} idtr_t;

static idt_entry_t idt[256] __attribute__((aligned(16)));
extern void (*editek_isr_table[32])(void);
extern void editek_load_idt(const idtr_t *idtr);
extern void editek_irq0_stub(void);
extern void editek_apic_timer_stub(void);
extern void editek_keyboard_irq1_stub(void);
extern void editek_mouse_irq12_stub(void);
extern void editek_syscall_stub(void);
extern void editek_apic_spurious_stub(void);
extern uint64_t *scheduler_on_timer(uint64_t *frame);
static volatile uint64_t timer_tick_count;
static volatile uint8_t keyboard_queue[64];
static volatile uint32_t keyboard_queue_head, keyboard_queue_tail;
static volatile uint64_t keyboard_irq_count;
static volatile uint8_t mouse_queue[64];
static volatile uint32_t mouse_queue_head, mouse_queue_tail;
static volatile uint64_t mouse_irq_count;

static uint16_t current_cs(void) {
    uint16_t value;
    __asm__ volatile ("mov %%cs, %0" : "=r"(value));
    return value;
}

static void set_gate(unsigned vector, void (*handler)(void), uint16_t selector) {
    uint64_t address = (uint64_t)(uintptr_t)handler;
    idt[vector].offset_low = (uint16_t)address;
    idt[vector].selector = selector;
    idt[vector].ist = 0;
    idt[vector].attributes = 0x8E;
    idt[vector].offset_mid = (uint16_t)(address >> 16);
    idt[vector].offset_high = (uint32_t)(address >> 32);
    idt[vector].reserved = 0;
}

void editek_idt_init(void) {
    boot_diag("EDITEK IDT: INIT ENTERED\r\n");
    /* The IDT is zero-initialized in .bss; only install the gates we use. */
    uint16_t selector = current_cs();
    boot_diag("EDITEK IDT: CODE SELECTOR READ\r\n");
    for (unsigned i = 0; i < 32; ++i)
        set_gate(i, editek_isr_table[i], selector);
    /* A dedicated TSS IST stack isolates double faults from a damaged
       current kernel stack and prevents an immediate triple-fault escalation. */
    idt[8].ist = 1;
    set_gate(32, editek_irq0_stub, selector);
    set_gate(0x40, editek_apic_timer_stub, selector);
    set_gate(0x41, editek_keyboard_irq1_stub, selector);
    set_gate(0x4C, editek_mouse_irq12_stub, selector);
    set_gate(0x80, editek_syscall_stub, selector);
    /* APIC spurious-vector interrupts are acknowledged by hardware semantics;
       the handler must return without issuing an EOI. */
    set_gate(0xFF, editek_apic_spurious_stub, selector);
    idt[0x80].attributes = 0xEE; /* Present, DPL 3, 64-bit interrupt gate. */
    boot_diag("EDITEK IDT: EXCEPTION GATES SET\r\n");
    idtr_t descriptor = { (uint16_t)(sizeof(idt) - 1), (uint64_t)(uintptr_t)idt };
    boot_diag("EDITEK IDT: LOADING IDTR\r\n");
    editek_load_idt(&descriptor);
    boot_diag("EDITEK IDT: IDTR LOADED\r\n");
}

static void serial_init(void) {
    const uint16_t ports[] = {0x3F9,0x3FB,0x3F8,0x3FB,0x3FA,0x3FC};
    const uint8_t values[] = {0x00,0x80,0x01,0x03,0xC7,0x0B};
    for (unsigned i=0;i<6;i++)
        __asm__ volatile ("outb %0, %1" :: "a"(values[i]), "Nd"(ports[i]));
}

static void serial_char(char c) {
    uint8_t ready;
    for (unsigned spin=0; spin<100000; ++spin) {
        __asm__ volatile ("inb %1, %0" : "=a"(ready) : "Nd"((uint16_t)0x3FD));
        if (ready & 0x20) break;
    }
    __asm__ volatile ("outb %0, %1" :: "a"((uint8_t)c), "Nd"((uint16_t)0x3F8));
}

static void serial_text(const char *s) {
    while (*s) serial_char(*s++);
}

static void serial_hex(uint64_t value) {
    static const char digits[] = "0123456789ABCDEF";
    serial_text("0x");
    for (int shift=60; shift>=0; shift-=4)
        serial_char(digits[(value >> shift) & 0xF]);
}

__attribute__((noreturn))
void editek_exception_handler(const editek_exception_frame_t *frame) {
    static const char *names[32] = {
        "DIVIDE ERROR","DEBUG","NMI","BREAKPOINT","OVERFLOW","BOUND RANGE",
        "INVALID OPCODE","DEVICE NOT AVAILABLE","DOUBLE FAULT","COPROCESSOR OVERRUN",
        "INVALID TSS","SEGMENT NOT PRESENT","STACK FAULT","GENERAL PROTECTION",
        "PAGE FAULT","RESERVED","X87 FLOATING POINT","ALIGNMENT CHECK",
        "MACHINE CHECK","SIMD FLOATING POINT","VIRTUALIZATION","CONTROL PROTECTION",
        "RESERVED","RESERVED","RESERVED","RESERVED","RESERVED","RESERVED",
        "HYPERVISOR INJECTION","VMM COMMUNICATION","SECURITY","RESERVED"
    };
    serial_init();
    serial_text("\r\nEDITEK OS: CPU EXCEPTION\r\n");
    serial_text("Vector: "); serial_hex(frame->vector); serial_text("\r\n");
    serial_text("Name: ");
    if (frame->vector < 32) serial_text(names[frame->vector]);
    else serial_text("UNKNOWN");
    serial_text("\r\nError: "); serial_hex(frame->error_code);
    serial_text("\r\nRIP: "); serial_hex(frame->rip);
    serial_text("\r\nCS: "); serial_hex(frame->cs);
    serial_text("\r\nRFLAGS: "); serial_hex(frame->rflags);
    if (frame->vector == 14u) {
        uint64_t fault_address;
        __asm__ volatile ("mov %%cr2, %0" : "=r"(fault_address));
        serial_text("\r\nCR2: "); serial_hex(fault_address);
    }
    serial_text("\r\nSystem halted.\r\n");
    for (;;) __asm__ volatile ("cli; hlt");
}

static void port_out8(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" :: "a"(value), "Nd"(port));
}
uint64_t *editek_timer_interrupt(const editek_irq_frame_t *frame) {
    ++timer_tick_count;
    /* Acknowledge the PIC before scheduling so the next timer IRQ can fire. */
    port_out8(0x20, 0x20);
    /* With xAPIC enabled, IRQ0 arrives through LINT0 ExtINT and needs a
       Local APIC EOI as well as the legacy PIC acknowledgement. */
    edi_apic_eoi();
    return scheduler_on_timer((uint64_t *)(uintptr_t)frame);
}
uint64_t *editek_apic_timer_interrupt(const editek_irq_frame_t *frame) {
    ++timer_tick_count;
    edi_apic_eoi();
    return scheduler_on_timer((uint64_t *)(uintptr_t)frame);
}

static uint8_t keyboard_in8(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
void editek_keyboard_irq1_interrupt(void) {
    uint8_t status = keyboard_in8(0x64);
    if (status & 1u) {
        uint8_t data = keyboard_in8(0x60);
        if (!(status & 0x20u)) {
            uint32_t head = keyboard_queue_head;
            if (head - keyboard_queue_tail < 64u) {
                keyboard_queue[head & 63u] = data;
                keyboard_queue_head = head + 1u;
            }
        }
    }
    ++keyboard_irq_count;
    edi_apic_eoi();
}
int editek_keyboard_read_scancode(void) {
    uint32_t tail = keyboard_queue_tail;
    if (tail == keyboard_queue_head) return -1;
    uint8_t value = keyboard_queue[tail & 63u];
    keyboard_queue_tail = tail + 1u;
    return value;
}
uint64_t editek_keyboard_irq_count_read(void) { return keyboard_irq_count; }

void editek_mouse_irq12_interrupt(void) {
    uint8_t status = keyboard_in8(0x64);
    if ((status & 0x21u) == 0x21u) {
        uint8_t data = keyboard_in8(0x60);
        uint32_t head = mouse_queue_head;
        if (head - mouse_queue_tail < 64u) {
            mouse_queue[head & 63u] = data;
            mouse_queue_head = head + 1u;
        }
    }
    ++mouse_irq_count;
    edi_apic_eoi();
}
int editek_mouse_read_byte(uint8_t *value) {
    if (!value) return 0;
    uint32_t tail = mouse_queue_tail;
    if (tail == mouse_queue_head) return 0;
    *value = mouse_queue[tail & 63u];
    mouse_queue_tail = tail + 1u;
    return 1;
}
uint64_t editek_mouse_irq_count_read(void) { return mouse_irq_count; }


uint64_t editek_timer_ticks(void) { return timer_tick_count; }
void editek_timer_init(void) {
    if (edi_apic_timer_start()) {
        port_out8(0x21, 0xFF);
        port_out8(0xA1, 0xFF);
        boot_diag("EDITEK APIC TIMER: 100 HZ ENABLED\r\n");
        __asm__ volatile ("sti");
        return;
    }
    boot_diag("EDITEK APIC TIMER: UNAVAILABLE - USING PIT FALLBACK\r\n");
    port_out8(0x20, 0x11); port_out8(0xA0, 0x11);
    port_out8(0x21, 0x20); port_out8(0xA1, 0x28);
    port_out8(0x21, 0x04); port_out8(0xA1, 0x02);
    port_out8(0x21, 0x01); port_out8(0xA1, 0x01);
    port_out8(0x21, 0xFE); port_out8(0xA1, 0xFF);
    uint16_t divisor = 11931;
    port_out8(0x43, 0x36);
    port_out8(0x40, (uint8_t)divisor);
    port_out8(0x40, (uint8_t)(divisor >> 8));
    __asm__ volatile ("sti");
}
