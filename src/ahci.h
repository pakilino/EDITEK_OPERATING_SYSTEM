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
/* Keep AHCI registers outside kernel_heap.c's 0xffffc00000000000
   256 MiB arena. That heap is initialized before PCI storage discovery. */
#define EDI_AHCI_MMIO_VIRTUAL_BASE 0xffffc10000000000ull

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

#define EDI_AHCI_REG_CAP2 0x24u
#define EDI_AHCI_REG_BOHC 0x28u
#define EDI_AHCI_CAP2_BOH (1u << 0)
#define EDI_AHCI_BOHC_BOS (1u << 0)
#define EDI_AHCI_BOHC_OOS (1u << 1)
#define EDI_AHCI_BOHC_BB  (1u << 4)

typedef uint32_t (*editek_ahci_mmio_read_fn)(void *context, uint32_t offset);
typedef int (*editek_ahci_mmio_write_fn)(void *context, uint32_t offset,
                                         uint32_t value);
typedef void (*editek_ahci_relax_fn)(void *context);
typedef struct {
    void *context;
    editek_ahci_mmio_read_fn read32;
    editek_ahci_mmio_write_fn write32;
    editek_ahci_relax_fn relax;
} editek_ahci_mmio_ops_t;

typedef enum {
    EDI_AHCI_HBA_PREPARE_OK = 0,
    EDI_AHCI_HBA_PREPARE_INVALID,
    EDI_AHCI_HBA_PREPARE_HANDOFF_WRITE_FAILED,
    EDI_AHCI_HBA_PREPARE_HANDOFF_TIMEOUT,
    EDI_AHCI_HBA_PREPARE_ENABLE_FAILED
} editek_ahci_hba_prepare_status_t;

/* Transfer ownership only when CAP2 advertises BOH, then enable AHCI mode.
   Polling is bounded. This deliberately does not reset the HBA, start ports,
   enable PCI bus mastering, or allocate/start DMA. */
static inline editek_ahci_hba_prepare_status_t editek_ahci_hba_prepare(
    const editek_ahci_mmio_ops_t *ops, uint32_t hba_version,
    uint32_t poll_limit) {
    if (!ops || !ops->read32 || !ops->write32 || !poll_limit)
        return EDI_AHCI_HBA_PREPARE_INVALID;

    /* CAP2/BOHC were introduced after AHCI 1.0/1.1. Some older
       controllers return all ones for these reserved offsets; do not treat
       that as a broken BAR when the version says CAP2 is not implemented. */
    uint32_t cap2 = 0u;
    if (hba_version >= 0x00010200u) {
        cap2 = ops->read32(ops->context, EDI_AHCI_REG_CAP2);
        if (cap2 == UINT32_MAX)
            return EDI_AHCI_HBA_PREPARE_INVALID;
    }

    if (cap2 & EDI_AHCI_CAP2_BOH) {
        uint32_t bohc = ops->read32(ops->context, EDI_AHCI_REG_BOHC);
        if (bohc == UINT32_MAX)
            return EDI_AHCI_HBA_PREPARE_INVALID;
        if (!(bohc & EDI_AHCI_BOHC_OOS) &&
            !ops->write32(ops->context, EDI_AHCI_REG_BOHC,
                          bohc | EDI_AHCI_BOHC_OOS))
            return EDI_AHCI_HBA_PREPARE_HANDOFF_WRITE_FAILED;

        unsigned released = 0;
        for (uint32_t i = 0; i < poll_limit; ++i) {
            bohc = ops->read32(ops->context, EDI_AHCI_REG_BOHC);
            if (bohc == UINT32_MAX)
                return EDI_AHCI_HBA_PREPARE_INVALID;
            if (!(bohc & (EDI_AHCI_BOHC_BOS | EDI_AHCI_BOHC_BB))) {
                released = 1;
                break;
            }
            if (ops->relax) ops->relax(ops->context);
        }
        if (!released)
            return EDI_AHCI_HBA_PREPARE_HANDOFF_TIMEOUT;
    }

    uint32_t ghc = ops->read32(ops->context, EDI_AHCI_REG_GHC);
    if (ghc == UINT32_MAX)
        return EDI_AHCI_HBA_PREPARE_INVALID;
    uint32_t requested = (ghc | EDI_AHCI_GHC_AE) & ~EDI_AHCI_GHC_IE;
    if (!ops->write32(ops->context, EDI_AHCI_REG_GHC, requested))
        return EDI_AHCI_HBA_PREPARE_ENABLE_FAILED;
    ghc = ops->read32(ops->context, EDI_AHCI_REG_GHC);
    if (ghc == UINT32_MAX || !(ghc & EDI_AHCI_GHC_AE) ||
        (ghc & EDI_AHCI_GHC_IE))
        return EDI_AHCI_HBA_PREPARE_ENABLE_FAILED;
    return EDI_AHCI_HBA_PREPARE_OK;
}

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

/* A SATA device is attached when DET=3. Firmware and virtual AHCI
   controllers may leave the link in Partial or Slumber before the first
   command; those are valid low-power states and must not hide the disk from
   the installer. The command engine wakes the link when I/O is issued. */
static inline int editek_ahci_port_link_active(uint32_t sata_status) {
    uint32_t det = sata_status & EDI_AHCI_PORT_SSTS_DET_MASK;
    uint32_t ipm = sata_status & EDI_AHCI_PORT_SSTS_IPM_MASK;
    return det == EDI_AHCI_PORT_SSTS_DET_PRESENT &&
           (ipm == EDI_AHCI_PORT_SSTS_IPM_ACTIVE ||
            ipm == 0x0200u || ipm == 0x0600u);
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

/* Read-only scan: reports active SATA disks only; no port engine is started. */
static inline int editek_ahci_scan_sata_ports(
    volatile editek_ahci_hba_regs_t *hba, uint32_t *sata_port_mask,
    unsigned *sata_port_count) {
    if (!hba || !sata_port_mask || !sata_port_count) return 0;
    uint32_t cap = hba->capabilities;
    uint32_t implemented = hba->ports_implemented;
    if (cap == UINT32_MAX) return 0;

    uint32_t found_mask = 0;
    unsigned found_count = 0;
    unsigned limit = editek_ahci_cap_port_count(cap);
    for (unsigned port = 0; port < limit; ++port) {
        if (!editek_ahci_port_implemented(implemented, port)) continue;
        uint32_t status = hba->ports[port].sata_status;
        uint32_t signature = hba->ports[port].signature;
        if (editek_ahci_port_device_type(status, signature) ==
            EDI_AHCI_DEVICE_SATA) {
            found_mask |= 1u << port;
            ++found_count;
        }
    }
    *sata_port_mask = found_mask;
    *sata_port_count = found_count;
    return 1;
}

#endif
