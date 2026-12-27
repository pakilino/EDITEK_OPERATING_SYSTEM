#include "apic.h"
#include <stddef.h>

#define IA32_APIC_BASE 0x1B
#define APIC_BASE_ENABLE (1ULL << 11)
#define APIC_BASE_X2 (1ULL << 10)
#define APIC_BASE_ADDR_MASK 0x0000000ffffff000ULL
#define LAPIC_ID 0x020
#define LAPIC_TPR 0x080
#define LAPIC_EOI 0x0B0
#define LAPIC_SVR 0x0F0
#define LAPIC_LVT_TIMER 0x320
#define LAPIC_LVT_THERMAL 0x330
#define LAPIC_LVT_PERF 0x340
#define LAPIC_LVT_LINT0 0x350
#define LAPIC_LVT_LINT1 0x360
#define LAPIC_LVT_ERROR 0x370
#define APIC_LVT_MASKED (1u << 16)
#define APIC_SPURIOUS_VECTOR 0xFFu

static volatile uint32_t *lapic;
static uint32_t lapic_id_value;

static uint64_t rdmsr(uint32_t msr) {
    uint32_t lo, hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}
static void wrmsr(uint32_t msr, uint64_t value) {
    __asm__ volatile ("wrmsr" :: "c"(msr), "a"((uint32_t)value),
                      "d"((uint32_t)(value >> 32)) : "memory");
}
static int add_ok(uint64_t a, uint64_t b, uint64_t *out) {
    if (a > UINT64_MAX - b) return 0;
    *out = a + b;
    return 1;
}
static volatile uint32_t *mmio32(uint64_t hhdm, uint64_t physical) {
    uint64_t virtual_address;
    if (!physical || (physical & 0xFFFu) ||
        !add_ok(hhdm, physical, &virtual_address) ||
        ((virtual_address >> 48) != 0 && (virtual_address >> 48) != 0xFFFFu))
        return 0;
    return (volatile uint32_t *)(uintptr_t)virtual_address;
}
static uint32_t lapic_read(uint32_t reg) {
    return lapic[reg / sizeof(uint32_t)];
}
static void lapic_write(uint32_t reg, uint32_t value) {
    lapic[reg / sizeof(uint32_t)] = value;
    (void)lapic_read(LAPIC_ID);
}
static uint32_t ioapic_read(volatile uint32_t *io, uint8_t reg) {
    io[0] = reg;
    __asm__ volatile ("mfence" ::: "memory");
    return io[4];
}
static void ioapic_write(volatile uint32_t *io, uint8_t reg, uint32_t value) {
    io[0] = reg;
    __asm__ volatile ("mfence" ::: "memory");
    io[4] = value;
    __asm__ volatile ("mfence" ::: "memory");
}
static int mask_ioapic(volatile uint32_t *io) {
    uint32_t version = ioapic_read(io, 1);
    uint32_t max_redir = (version >> 16) & 0xFFu;
    if (max_redir > 119u) return 0;
    for (uint32_t i = 0; i <= max_redir; ++i) {
        uint8_t low_reg = (uint8_t)(0x10u + i * 2u);
        uint8_t high_reg = (uint8_t)(low_reg + 1u);
        uint32_t low = ioapic_read(io, low_reg);
        uint32_t high = ioapic_read(io, high_reg);
        ioapic_write(io, high_reg, high);
        ioapic_write(io, low_reg, low | APIC_LVT_MASKED);
    }
    return 1;
}

int edi_apic_init(const edi_acpi_info_t *info, uint64_t hhdm_offset) {
    if (!info || !info->has_madt || !info->local_apic_address ||
        !info->ioapic_count || info->ioapic_count > EDI_ACPI_MAX_IOAPICS)
        return 0;
    uint64_t base_msr = rdmsr(IA32_APIC_BASE);
    /* x2APIC uses MSR-based register access; never treat it as MMIO. */
    if (base_msr & APIC_BASE_X2) return 0;

    uint64_t physical = info->local_apic_address;
    if ((physical & 0xFFFu) || (physical & ~APIC_BASE_ADDR_MASK)) return 0;
    base_msr &= ~APIC_BASE_ADDR_MASK;
    base_msr |= physical & APIC_BASE_ADDR_MASK;
    base_msr |= APIC_BASE_ENABLE;
    wrmsr(IA32_APIC_BASE, base_msr);

    lapic = mmio32(hhdm_offset, physical);
    if (!lapic) return 0;
    lapic_write(LAPIC_TPR, 0);
    lapic_write(LAPIC_LVT_TIMER, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_THERMAL, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_PERF, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_LINT0, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_LINT1, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_ERROR, APIC_LVT_MASKED);
    lapic_write(LAPIC_SVR, (1u << 8) | APIC_SPURIOUS_VECTOR);
    lapic_id_value = lapic_read(LAPIC_ID) >> 24;

    /* Mask all external interrupt inputs before any redirection is enabled. */
    for (size_t i = 0; i < info->ioapic_count; ++i) {
        volatile uint32_t *io = mmio32(hhdm_offset, info->ioapics[i].address);
        if (!io || !mask_ioapic(io)) {
            lapic_write(LAPIC_SVR, APIC_SPURIOUS_VECTOR);
            lapic = 0;
            return 0;
        }
    }
    return 1;
}
uint32_t edi_apic_id(void) { return lapic ? lapic_id_value : 0; }
void edi_apic_eoi(void) { if (lapic) lapic_write(LAPIC_EOI, 0); }
