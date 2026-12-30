#ifndef EDITEK_PCI_H
#define EDITEK_PCI_H
#include <stdint.h>
#include <stddef.h>
#define EDI_PCI_BAR_COUNT 6u
typedef uint32_t (*editek_pci_read_fn)(void *context, uint8_t bus, uint8_t device,
                                       uint8_t function, uint8_t offset);
typedef int (*editek_pci_write_fn)(void *context, uint8_t bus, uint8_t device,
                                   uint8_t function, uint8_t offset, uint32_t value);
typedef struct {
    uint8_t bus, device, function, header_type;
    uint16_t vendor_id, device_id, command, status;
    uint8_t class_code, subclass, programming_interface, revision;
    uint8_t interrupt_line, interrupt_pin;
    uint32_t bars[EDI_PCI_BAR_COUNT];
} editek_pci_device_t;
typedef int (*editek_pci_visit_fn)(void *context, const editek_pci_device_t *device);
uint32_t editek_pci_config_read32(uint8_t bus, uint8_t device, uint8_t function, uint8_t offset);
int editek_pci_config_write32(uint8_t bus, uint8_t device, uint8_t function,
                              uint8_t offset, uint32_t value);
int editek_pci_enable_mmio_decode(editek_pci_read_fn read_config,
                                  editek_pci_write_fn write_config,
                                  void *context, uint8_t bus,
                                  uint8_t device, uint8_t function);
int editek_pci_enable_bus_master(editek_pci_read_fn read_config,
                                 editek_pci_write_fn write_config,
                                 void *context, uint8_t bus,
                                 uint8_t device, uint8_t function);
int editek_pci_enable_mmio_bus_master(editek_pci_read_fn read_config,
                                      editek_pci_write_fn write_config,
                                      void *context, uint8_t bus,
                                      uint8_t device, uint8_t function);
size_t editek_pci_enumerate(editek_pci_read_fn read_config, void *read_context,
                            editek_pci_visit_fn visit, void *visit_context);
#endif
