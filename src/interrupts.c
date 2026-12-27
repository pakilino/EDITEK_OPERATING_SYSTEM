#include <stdint.h>
#include <stddef.h>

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

typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rsi, rdi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error_code, rip, cs, rflags;
} exception_frame_t;

static idt_entry_t idt[256] __attribute__((aligned(16)));
extern void (*editek_isr_table[32])(void);
extern void editek_load_idt(const idtr_t *idtr);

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
    for (size_t i = 0; i < 256; ++i) {
        idt[i].offset_low = 0;
        idt[i].selector = 0;
        idt[i].ist = 0;
        idt[i].attributes = 0;
        idt[i].offset_mid = 0;
        idt[i].offset_high = 0;
        idt[i].reserved = 0;
    }
    boot_diag("EDITEK IDT: TABLE CLEARED\r\n");
    uint16_t selector = current_cs();
    for (unsigned i = 0; i < 32; ++i)
        set_gate(i, editek_isr_table[i], selector);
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
