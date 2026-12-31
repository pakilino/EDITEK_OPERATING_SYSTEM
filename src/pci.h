#ifndef EDITEK_PCI_H
#define EDITEK_PCI_H
#include <stdint.h>
#include <stddef.h>
#define EDI_PCI_BAR_COUNT 6u
typedef uint16_t (*editek_pci_read16_fn)(void *context, uint8_t bus, uint8_t device,
                                          uint8_t function, uint8_t offset);
typedef int (*editek_pci_write16_fn)(void *context, uint8_t bus, uint8_t device,
                                     uint8_t function, uint8_t offset, uint16_t value);
typedef uint32_t (*editek_pci_read_fn)(void *context, uint8_t bus, uint8_t device,
                                       uint8_t function, uint8_t offset);
typedef struct {
    uint8_t bus, device, function, header_type;
    uint16_t vendor_id, device_id, command, status;
    uint8_t class_code, subclass, programming_interface, revision;
    uint8_t interrupt_line, interrupt_pin;
    uint32_t bars[EDI_PCI_BAR_COUNT];
} editek_pci_device_t;
typedef int (*editek_pci_visit_fn)(void *context, const editek_pci_device_t *device);
/* PCI IDE programming-interface bits describe active channel mode:
   bit 0 = primary native mode, bit 2 = secondary native mode. */
static inline uint8_t editek_pci_ide_compatibility_channels(
    uint8_t class_code, uint8_t subclass, uint8_t programming_interface) {
    if (class_code != 0x01u || subclass != 0x01u) return 0;
    uint8_t mask = 0;
    if (!(programming_interface & 0x01u)) mask |= 0x01u;
    if (!(programming_interface & 0x04u)) mask |= 0x02u;
    return mask;
}
static inline int editek_pci_is_ahci_controller(uint8_t class_code, uint8_t subclass) {
    return class_code == 0x01u && subclass == 0x06u;
}
/* AHCI controllers use mass-storage/SATA class 01/06 and programming interface 01. */
static inline int editek_pci_is_ahci_1_0_controller(uint8_t class_code,
                                                     uint8_t subclass,
                                                     uint8_t programming_interface) {
    return editek_pci_is_ahci_controller(class_code, subclass) &&
           programming_interface == 0x01u;
}

#define EDI_PCI_COMMAND_MEMORY_SPACE (1u << 1)
#define EDI_PCI_COMMAND_BUS_MASTER (1u << 2)
static inline uint16_t editek_pci_command_enable_bus_master(uint16_t command) {
    return (uint16_t)(command | EDI_PCI_COMMAND_BUS_MASTER);
}
static inline uint16_t editek_pci_command_disable_bus_master(uint16_t command) {
    return (uint16_t)(command & (uint16_t)~EDI_PCI_COMMAND_BUS_MASTER);
}
static inline int editek_pci_command_bus_master_enabled(uint16_t command) {
    return (command & EDI_PCI_COMMAND_BUS_MASTER) != 0u;
}
/* Preserve all existing command bits; do not enable bus mastering here. */
static inline uint16_t editek_pci_command_enable_memory_space(uint16_t command) {
    return (uint16_t)(command | EDI_PCI_COMMAND_MEMORY_SPACE);
}
static inline int editek_pci_command_memory_space_enabled(uint16_t command) {
    return (command & EDI_PCI_COMMAND_MEMORY_SPACE) != 0u;
}
static inline int editek_pci_is_nvme_controller(uint8_t class_code, uint8_t subclass) {
    return class_code == 0x01u && subclass == 0x08u;
}

uint32_t editek_pci_config_read32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset);
uint16_t editek_pci_config_read16(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset);
int editek_pci_config_write16(uint8_t bus, uint8_t device, uint8_t function,
                              uint8_t offset, uint16_t value);
/* Enables only PCI Memory Space; preserves other command bits and verifies readback. */
int editek_pci_enable_memory_space(editek_pci_read16_fn read_config,
                                   editek_pci_write16_fn write_config, void *context,
                                   uint8_t bus, uint8_t device, uint8_t function);
/* Bus mastering is enabled only after all controller DMA structures are ready. */
int editek_pci_enable_bus_master(editek_pci_read16_fn read_config,
                                editek_pci_write16_fn write_config, void *context,
                                uint8_t bus, uint8_t device, uint8_t function);
int editek_pci_disable_bus_master(editek_pci_read16_fn read_config,
                                 editek_pci_write16_fn write_config, void *context,
                                 uint8_t bus, uint8_t device, uint8_t function);
size_t editek_pci_enumerate(editek_pci_read_fn read_config, void *read_context,
                            editek_pci_visit_fn visit, void *visit_context);
#endif
