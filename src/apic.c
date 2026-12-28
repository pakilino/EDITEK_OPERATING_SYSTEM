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
#define LAPIC_TIMER_DIVIDE 0x3E0
#define LAPIC_TIMER_INITIAL 0x380
#define LAPIC_TIMER_CURRENT 0x390
#define APIC_TIMER_VECTOR 0x40u
#define APIC_LVT_MASKED (1u << 16)
#define APIC_SPURIOUS_VECTOR 0xFFu
#define APIC_MMIO_VIRTUAL_BASE 0xffffd00000000000ULL

static volatile uint32_t *lapic;
static volatile uint32_t *ioapic_bases[EDI_ACPI_MAX_IOAPICS];
static uint32_t lapic_id_value;
static uint64_t tsc_frequency_hz;
static uint32_t ioapic_gsi_count[EDI_ACPI_MAX_IOAPICS];
static uint32_t ioapic_gsi_base[EDI_ACPI_MAX_IOAPICS];
static edi_acpi_irq_override_t route_overrides[EDI_ACPI_MAX_OVERRIDES];
static size_t route_override_count;

static uint64_t rdmsr(uint32_t msr) {
    uint32_t lo, hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}
static void wrmsr(uint32_t msr, uint64_t value) {
    __asm__ volatile ("wrmsr" :: "c"(msr), "a"((uint32_t)value),
                      "d"((uint32_t)(value >> 32)) : "memory");
}
static int valid_mmio_physical(uint64_t physical) {
    return physical && !(physical & 0xFFFu) &&
           !(physical & ~APIC_BASE_ADDR_MASK);
}
static volatile uint32_t *map_mmio_page(vmm_space_t *space,
                                        uint64_t physical, size_t slot) {
    if (!space || !valid_mmio_physical(physical) ||
        slot > EDI_ACPI_MAX_IOAPICS) return 0;
    uint64_t virtual_address = APIC_MMIO_VIRTUAL_BASE +
                               (uint64_t)slot * VMM_PAGE_SIZE;
    if (virtual_address < APIC_MMIO_VIRTUAL_BASE) return 0;
    uint64_t flags = VMM_PAGE_WRITABLE |
                     VMM_PAGE_WRITE_THROUGH | VMM_PAGE_CACHE_DISABLE;
    if (!vmm_map_page(space, virtual_address, physical, flags)) return 0;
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
static int mask_ioapic(volatile uint32_t *io, size_t index) {
    uint32_t version = ioapic_read(io, 1);
    uint32_t max_redir = (version >> 16) & 0xFFu;
    if (max_redir > 119u ||
        ioapic_gsi_base[index] > UINT32_MAX - max_redir) return 0;
    ioapic_gsi_count[index] = max_redir + 1u;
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

int edi_apic_init(const edi_acpi_info_t *info, vmm_space_t *kernel_space, uint64_t tsc_hz) {
    if (!info || !kernel_space || !info->has_madt ||
        !info->local_apic_address || !info->ioapic_count ||
        info->ioapic_count > EDI_ACPI_MAX_IOAPICS ||
        !valid_mmio_physical(info->local_apic_address)) return 0;

    uint64_t base_msr = rdmsr(IA32_APIC_BASE);
    /* x2APIC uses MSR-based register access; never treat it as MMIO. */
    if (base_msr & APIC_BASE_X2) return 0;

    for (size_t i = 0; i < EDI_ACPI_MAX_IOAPICS; ++i) {
        ioapic_bases[i] = 0;
        ioapic_gsi_base[i] = 0;
        ioapic_gsi_count[i] = 0;
    }
    lapic = 0;
    route_override_count = 0;

    /* Limine base revision 4 does not promise HHDM mappings for arbitrary
       device MMIO. Install explicit uncached mappings in a reserved VA slot. */
    volatile uint32_t *new_lapic =
        map_mmio_page(kernel_space, info->local_apic_address, 0);
    if (!new_lapic) return 0;
    for (size_t i = 0; i < info->ioapic_count; ++i) {
        ioapic_gsi_base[i] = info->ioapics[i].gsi_base;
        ioapic_bases[i] = map_mmio_page(kernel_space,
                                         info->ioapics[i].address, i + 1);
        if (!ioapic_bases[i]) return 0;
    }

    tsc_frequency_hz = tsc_hz;
    if (info->override_count > EDI_ACPI_MAX_OVERRIDES) return 0;
    route_override_count = info->override_count;
    for (size_t i = 0; i < route_override_count; ++i)
        route_overrides[i] = info->overrides[i];
    uint64_t physical = info->local_apic_address;
    base_msr &= ~APIC_BASE_ADDR_MASK;
    base_msr |= physical & APIC_BASE_ADDR_MASK;
    base_msr |= APIC_BASE_ENABLE;
    wrmsr(IA32_APIC_BASE, base_msr);
    lapic = new_lapic;

    /* Keep local sources masked until their IDT handlers are installed. */
    lapic_write(LAPIC_TPR, 0);
    lapic_write(LAPIC_LVT_TIMER, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_THERMAL, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_PERF, APIC_LVT_MASKED);
    /* Keep legacy PIC delivery operational through LINT0 ExtINT. */
    lapic_write(LAPIC_LVT_LINT0, (7u << 8));
    lapic_write(LAPIC_LVT_LINT1, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_ERROR, APIC_LVT_MASKED);
    lapic_write(LAPIC_SVR, (1u << 8) | APIC_SPURIOUS_VECTOR);
    lapic_id_value = lapic_read(LAPIC_ID) >> 24;

    for (size_t i = 0; i < info->ioapic_count; ++i) {
        if (!mask_ioapic(ioapic_bases[i], i)) {
            lapic_write(LAPIC_SVR, APIC_SPURIOUS_VECTOR);
            lapic = 0;
            return 0;
        }
    }
    if (!edi_apic_gsi_ranges_valid(ioapic_gsi_base, ioapic_gsi_count,
                                   info->ioapic_count)) {
        lapic_write(LAPIC_SVR, APIC_SPURIOUS_VECTOR);
        lapic = 0;
        return 0;
    }
    return 1;
}
uint32_t edi_apic_id(void) { return lapic ? lapic_id_value : 0; }
void edi_apic_eoi(void) { if (lapic) lapic_write(LAPIC_EOI, 0); }

int edi_apic_route_isa_irq(uint8_t irq, uint8_t vector) {
    if (!lapic || irq > 15u || vector < 0x20u || vector == 0x80u ||
        vector == 0xFFu || lapic_id_value > 255u) return 0;
    uint32_t gsi = irq;
    uint16_t flags = 0;
    unsigned matches = 0;
    for (size_t i = 0; i < route_override_count; ++i) {
        if (route_overrides[i].bus == 0u && route_overrides[i].source == irq) {
            gsi = route_overrides[i].gsi;
            flags = route_overrides[i].flags;
            ++matches;
        }
    }
    if (matches > 1u || (flags & 0xFFF0u)) return 0;
    uint16_t polarity = flags & 3u, trigger = (flags >> 2) & 3u;
    if (polarity == 2u || trigger == 2u) return 0;
    if (!polarity) polarity = 1u; /* ISA conforming default: active high. */
    if (!trigger) trigger = 1u;   /* ISA conforming default: edge triggered. */

    size_t controller = EDI_ACPI_MAX_IOAPICS;
    uint32_t pin = 0;
    for (size_t i = 0; i < EDI_ACPI_MAX_IOAPICS; ++i) {
        if (!ioapic_bases[i] || !ioapic_gsi_count[i]) continue;
        if (gsi >= ioapic_gsi_base[i] &&
            (uint64_t)gsi < (uint64_t)ioapic_gsi_base[i] + ioapic_gsi_count[i]) {
            if (controller != EDI_ACPI_MAX_IOAPICS) return 0;
            controller = i;
            pin = gsi - ioapic_gsi_base[i];
        }
    }
    if (controller == EDI_ACPI_MAX_IOAPICS) return 0;

    uint64_t rflags;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(rflags) :: "memory");
    volatile uint32_t *io = ioapic_bases[controller];
    uint8_t low_reg = (uint8_t)(0x10u + pin * 2u);
    uint8_t high_reg = (uint8_t)(low_reg + 1u);
    uint32_t low = vector | (polarity == 3u ? (1u << 13) : 0u) |
                   (trigger == 3u ? (1u << 15) : 0u);
    uint32_t high = lapic_id_value << 24;
    ioapic_write(io, low_reg, low | APIC_LVT_MASKED);
    ioapic_write(io, high_reg, high);
    ioapic_write(io, low_reg, low);
    if (rflags & (1u << 9)) __asm__ volatile ("sti" ::: "memory");
    return 1;
}

static uint64_t read_tsc(void) {
    uint32_t lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}
int edi_apic_timer_start(void) {
    if (!lapic || tsc_frequency_hz < 1000u) return 0;
    lapic_write(LAPIC_LVT_TIMER, APIC_LVT_MASKED | APIC_TIMER_VECTOR);
    lapic_write(LAPIC_TIMER_DIVIDE, 0x3u); /* divide by 16 */
    lapic_write(LAPIC_TIMER_INITIAL, 0xFFFFFFFFu);
    uint64_t start = read_tsc();
    uint64_t sample = tsc_frequency_hz / 50u; /* 20 ms reference interval */
    if (!sample) return 0;
    while ((uint64_t)(read_tsc() - start) < sample)
        __asm__ volatile ("pause");
    uint32_t current = lapic_read(LAPIC_TIMER_CURRENT);
    uint32_t elapsed = 0xFFFFFFFFu - current;
    if (elapsed < 100u) return 0;
    uint64_t timer_hz = (uint64_t)elapsed * 50u;
    uint64_t periodic_count = timer_hz / 100u;
    if (!periodic_count || periodic_count > 0xFFFFFFFFu) return 0;

    /* LINT0 no longer needs to relay PIC interrupts once PIC lines are masked. */
    lapic_write(LAPIC_LVT_LINT0, APIC_LVT_MASKED);
    lapic_write(LAPIC_LVT_TIMER, APIC_TIMER_VECTOR | (1u << 17));
    lapic_write(LAPIC_TIMER_INITIAL, (uint32_t)periodic_count);
    return 1;
}
