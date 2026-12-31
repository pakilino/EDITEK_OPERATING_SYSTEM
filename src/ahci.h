#ifndef EDITEK_AHCI_H
#define EDITEK_AHCI_H

#include <stdint.h>
#include <stddef.h>
#include "paging.h"

#define EDI_AHCI_PORT_BASE 0x100u
#define EDI_AHCI_PORT_STRIDE 0x80u
#define EDI_AHCI_MMIO_MIN_SIZE (EDI_AHCI_PORT_BASE + 32u * EDI_AHCI_PORT_STRIDE)

/* AHCI ABAR must be a non-zero, 32-bit memory BAR. BAR5 cannot be the
   lower half of a 64-bit BAR because PCI has no BAR6. */
static inline int editek_ahci_decode_abar(uint32_t bar5, uint64_t *physical_base) {
    if (!physical_base || (bar5 & 1u) || ((bar5 >> 1) & 3u) != 0u)
        return 0;
    uint32_t base = bar5 & ~0x0fu;
    if (!base)
        return 0;
    *physical_base = base;
    return 1;
}


/* Validate the complete AHCI MMIO mapping before changing page tables.
   The caller supplies an unused, page-aligned virtual range and then passes
   the returned physical base/rounded length to vmm_map_mmio_range(). */
static inline int editek_ahci_abar_mapping_preflight(
    uint32_t bar5, uint64_t virtual_base, uint64_t requested_length,
    uint64_t *physical_base, uint64_t *mapped_length) {
    if (!physical_base || !mapped_length || !virtual_base ||
        (virtual_base & 0xfffu) || requested_length < EDI_AHCI_MMIO_MIN_SIZE ||
        requested_length > UINT64_MAX - 0xfffu)
        return 0;
    uint64_t physical = 0;
    if (!editek_ahci_decode_abar(bar5, &physical))
        return 0;
    uint64_t rounded = (requested_length + 0xfffu) & ~0xfffull;
    if (!rounded || rounded > 0x100000000ull - physical ||
        rounded > UINT64_MAX - virtual_base)
        return 0;
    uint64_t last = virtual_base + rounded - 1u;
    uint64_t first_upper = virtual_base >> 48;
    uint64_t last_upper = last >> 48;
    int first_canonical = ((virtual_base & (1ull << 47)) == 0)
        ? first_upper == 0 : first_upper == 0xffffu;
    int last_canonical = ((last & (1ull << 47)) == 0)
        ? last_upper == 0 : last_upper == 0xffffu;
    if (!first_canonical || !last_canonical ||
        first_upper != last_upper)
        return 0;
    *physical_base = physical;
    *mapped_length = rounded;
    return 1;
}

#define EDI_AHCI_REG_CAP 0x00u
#define EDI_AHCI_REG_GHC 0x04u
#define EDI_AHCI_REG_IS  0x08u
#define EDI_AHCI_REG_PI  0x0Cu
#define EDI_AHCI_REG_VS  0x10u
#define EDI_AHCI_PORT_BASE 0x100u
#define EDI_AHCI_PORT_STRIDE 0x80u

/* AHCI HBA register window. All fields are volatile MMIO registers;
   reserved/vendor areas preserve the hardware-defined register offsets. */
typedef struct {
    volatile uint32_t command_list_base;
    volatile uint32_t command_list_base_upper;
    volatile uint32_t fis_base;
    volatile uint32_t fis_base_upper;
    volatile uint32_t interrupt_status;
    volatile uint32_t interrupt_enable;
    volatile uint32_t command;
    volatile uint32_t reserved0;
    volatile uint32_t task_file_data;
    volatile uint32_t signature;
    volatile uint32_t sata_status;
    volatile uint32_t sata_control;
    volatile uint32_t sata_error;
    volatile uint32_t sata_active;
    volatile uint32_t command_issue;
    volatile uint32_t sata_notification;
    volatile uint32_t fis_based_switching;
    volatile uint32_t device_sleep;
    volatile uint32_t reserved1[10];
    volatile uint32_t vendor[4];
} editek_ahci_port_regs_t;

/* One dedicated kernel MMIO slot. Mapping fails safely if any page is occupied. */
#define EDI_AHCI_MMIO_VIRTUAL_BASE 0xffffc00000000000ull

typedef struct {
    volatile uint32_t capabilities;
    volatile uint32_t global_host_control;
    volatile uint32_t interrupt_status;
    volatile uint32_t ports_implemented;
    volatile uint32_t version;
    volatile uint32_t command_completion_control;
    volatile uint32_t command_completion_ports;
    volatile uint32_t enclosure_management_location;
    volatile uint32_t enclosure_management_control;
    volatile uint32_t capabilities_extended;
    volatile uint32_t bios_handoff_control;
    volatile uint32_t reserved[29];
    volatile uint32_t vendor[24];
    editek_ahci_port_regs_t ports[32];
} editek_ahci_hba_regs_t;

/* Map the standard AHCI register aperture with UC/WC-safe VMM attributes.
   This maps registers only: it does not reset or enable the HBA or DMA. */
static inline int editek_ahci_map_abar(
    vmm_space_t *space, uint32_t bar5, uint64_t virtual_base,
    editek_ahci_hba_regs_t **registers, uint64_t *mapped_length) {
    if (!space || !registers || !mapped_length) return 0;
    uint64_t physical = 0, length = 0;
    if (!editek_ahci_abar_mapping_preflight(
            bar5, virtual_base, EDI_AHCI_MMIO_MIN_SIZE,
            &physical, &length))
        return 0;
    if (!vmm_map_mmio_range(space, virtual_base, physical, length))
        return 0;
    *registers = (editek_ahci_hba_regs_t *)(uintptr_t)virtual_base;
    *mapped_length = length;
    return 1;
}

_Static_assert(sizeof(editek_ahci_port_regs_t) == EDI_AHCI_PORT_STRIDE,
               "AHCI port register stride mismatch");
_Static_assert(offsetof(editek_ahci_hba_regs_t, ports) == EDI_AHCI_PORT_BASE,
               "AHCI port register base mismatch");
_Static_assert(sizeof(editek_ahci_hba_regs_t) == EDI_AHCI_MMIO_MIN_SIZE,
               "AHCI HBA register window size mismatch");

#define EDI_AHCI_CAP_S64A (1u << 31)
#define EDI_AHCI_CAP_SNCQ (1u << 30)
#define EDI_AHCI_GHC_HR (1u << 0)
#define EDI_AHCI_GHC_IE (1u << 1)
#define EDI_AHCI_GHC_AE (1u << 31)

#define EDI_AHCI_PORT_SSTS_DET_MASK 0x0fu
#define EDI_AHCI_PORT_SSTS_DET_PRESENT 0x03u
#define EDI_AHCI_PORT_SSTS_IPM_MASK 0x0f00u
#define EDI_AHCI_PORT_SSTS_IPM_ACTIVE 0x0100u
#define EDI_AHCI_SIG_SATA  0x00000101u
#define EDI_AHCI_SIG_ATAPI 0xeb140101u
#define EDI_AHCI_SIG_SEMB  0xc33c0101u
#define EDI_AHCI_SIG_PM    0x96690101u

typedef enum {
    EDI_AHCI_DEVICE_NONE = 0,
    EDI_AHCI_DEVICE_SATA,
    EDI_AHCI_DEVICE_ATAPI,
    EDI_AHCI_DEVICE_SEMB,
    EDI_AHCI_DEVICE_PORT_MULTIPLIER,
    EDI_AHCI_DEVICE_UNKNOWN
} editek_ahci_device_type_t;

/* A usable SATA link requires DET=3 (device present/communication) and
   IPM=1 (active). A detected signature without an active link is ignored. */
static inline int editek_ahci_port_link_active(uint32_t sata_status) {
    return (sata_status & EDI_AHCI_PORT_SSTS_DET_MASK) ==
               EDI_AHCI_PORT_SSTS_DET_PRESENT &&
           (sata_status & EDI_AHCI_PORT_SSTS_IPM_MASK) ==
               EDI_AHCI_PORT_SSTS_IPM_ACTIVE;
}

static inline editek_ahci_device_type_t editek_ahci_port_device_type(
    uint32_t sata_status, uint32_t signature) {
    if (!editek_ahci_port_link_active(sata_status))
        return EDI_AHCI_DEVICE_NONE;
    switch (signature) {
        case EDI_AHCI_SIG_SATA: return EDI_AHCI_DEVICE_SATA;
        case EDI_AHCI_SIG_ATAPI: return EDI_AHCI_DEVICE_ATAPI;
        case EDI_AHCI_SIG_SEMB: return EDI_AHCI_DEVICE_SEMB;
        case EDI_AHCI_SIG_PM: return EDI_AHCI_DEVICE_PORT_MULTIPLIER;
        default: return EDI_AHCI_DEVICE_UNKNOWN;
    }
}

/* CAP.NP and CAP.NCS are zero-based maximum indices. */
static inline unsigned editek_ahci_cap_port_count(uint32_t cap) {
    return (unsigned)(cap & 0x1fu) + 1u;
}
static inline unsigned editek_ahci_cap_command_slots(uint32_t cap) {
    return (unsigned)((cap >> 8) & 0x1fu) + 1u;
}
static inline int editek_ahci_has_64bit_dma(uint32_t cap) {
    return (cap & EDI_AHCI_CAP_S64A) != 0;
}
static inline int editek_ahci_has_ncq(uint32_t cap) {
    return (cap & EDI_AHCI_CAP_SNCQ) != 0;
}
static inline int editek_ahci_port_implemented(uint32_t implemented,
                                                unsigned port) {
    return port < 32u && (implemented & (1u << port)) != 0;
}

/* PI may contain bits above CAP.NP on malformed/quirky controllers. */
static inline int editek_ahci_port_index_valid(uint32_t capabilities,
                                               uint32_t implemented,
                                               unsigned port) {
    return port < editek_ahci_cap_port_count(capabilities) &&
           editek_ahci_port_implemented(implemented, port);
}

static inline unsigned editek_ahci_implemented_port_count(
    uint32_t capabilities, uint32_t implemented) {
    unsigned limit = editek_ahci_cap_port_count(capabilities);
    unsigned count = 0;
    for (unsigned port = 0; port < limit; ++port)
        if (editek_ahci_port_implemented(implemented, port)) ++count;
    return count;
}

#endif
