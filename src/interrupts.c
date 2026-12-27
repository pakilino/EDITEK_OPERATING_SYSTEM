#include <stdint.h>
#include <stddef.h>
#include "idt.h"
#include "gdt.h"

/* Must match the register push order in interrupt_stubs.S. */
typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags;
} exception_frame_t;

_Static_assert(offsetof(exception_frame_t, vector) == 120u, "ISR vector offset mismatch");
_Static_assert(offsetof(exception_frame_t, error_code) == 128u, "ISR error-code offset mismatch");
_Static_assert(offsetof(exception_frame_t, rip) == 136u, "ISR RIP offset mismatch");
_Static_assert(offsetof(exception_frame_t, rflags) == 152u, "ISR RFLAGS offset mismatch");
_Static_assert(sizeof(exception_frame_t) == 160u, "ISR frame size mismatch");

#define EDITEK_INTERRUPT_STACK_SIZE 16384u
static uint8_t kernel_stack[EDITEK_INTERRUPT_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t double_fault_stack[EDITEK_INTERRUPT_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t nmi_stack[EDITEK_INTERRUPT_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t machine_check_stack[EDITEK_INTERRUPT_STACK_SIZE] __attribute__((aligned(16)));
static struct editek_gdt_state gdt_state;
static struct editek_gdt_pointer gdtr;
static struct editek_idt_entry idt[EDITEK_IDT_ENTRIES] __attribute__((aligned(16)));
extern void (*editek_isr_table[EDITEK_EXCEPTION_VECTORS])(void);
extern void editek_load_idt(const struct editek_idtr *idtr);

/* Prepare GDT/TSS/IDT data and dedicated stacks without loading CPU tables. */
int editek_interrupt_tables_prepare(void) {
    const uint64_t kernel_top = (uint64_t)(uintptr_t)&kernel_stack[sizeof(kernel_stack)];
    const uint64_t df_top = (uint64_t)(uintptr_t)&double_fault_stack[sizeof(double_fault_stack)];
    const uint64_t nmi_top = (uint64_t)(uintptr_t)&nmi_stack[sizeof(nmi_stack)];
    const uint64_t mc_top = (uint64_t)(uintptr_t)&machine_check_stack[sizeof(machine_check_stack)];
    if (!editek_gdt_prepare(&gdt_state, kernel_top) ||
        !editek_gdt_set_ist(&gdt_state, 1u, df_top) ||
        !editek_gdt_set_ist(&gdt_state, 2u, nmi_top) ||
        !editek_gdt_set_ist(&gdt_state, 3u, mc_top) ||
        !editek_gdt_pointer_prepare(&gdt_state, &gdtr) ||
        !editek_idt_build(idt, EDITEK_IDT_ENTRIES, editek_isr_table,
                          EDITEK_GDT_KERNEL_CODE_SELECTOR) ||
        !editek_idt_set_ist(idt, EDITEK_IDT_ENTRIES, 8u, 1u) ||
        !editek_idt_set_ist(idt, EDITEK_IDT_ENTRIES, 2u, 2u) ||
        !editek_idt_set_ist(idt, EDITEK_IDT_ENTRIES, 18u, 3u)) return 0;
    return 1;
}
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
    struct editek_idtr descriptor;
    uint16_t selector = current_cs();
    if (!editek_idt_build(idt, EDITEK_IDT_ENTRIES, editek_isr_table, selector) ||
        !editek_idtr_prepare(idt, EDITEK_IDT_ENTRIES, &descriptor)) {
        for (;;) __asm__ volatile ("cli; hlt");
    }
    editek_load_idt(&descriptor);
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
void editek_exception_handler(const exception_frame_t *frame) {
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
    serial_text("\r\nSystem halted.\r\n");
    for (;;) __asm__ volatile ("cli; hlt");
}
