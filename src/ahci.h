#ifndef EDITEK_AHCI_H
#define EDITEK_AHCI_H

#include <stdint.h>
#include <stddef.h>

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

#define EDI_AHCI_REG_CAP 0x00u
#define EDI_AHCI_REG_GHC 0x04u
#define EDI_AHCI_REG_IS  0x08u
#define EDI_AHCI_REG_PI  0x0Cu
#define EDI_AHCI_REG_VS  0x10u
#define EDI_AHCI_PORT_BASE 0x100u
#define EDI_AHCI_PORT_STRIDE 0x80u
#define EDI_AHCI_MMIO_MIN_SIZE (EDI_AHCI_PORT_BASE + 32u * EDI_AHCI_PORT_STRIDE)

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

#endif
