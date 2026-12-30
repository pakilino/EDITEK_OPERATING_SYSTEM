#include "ahci_probe.h"

#include <stddef.h>
#include <stdint.h>

#define PCI_CLASS_MASS_STORAGE 0x01u
#define PCI_SUBCLASS_SATA       0x06u
#define PCI_PROGIF_AHCI         0x01u
#define PCI_BAR_IO              0x01u
#define PCI_BAR_MEM_TYPE_MASK   0x06u
#define PCI_BAR_MEM_32          0x00u
#define PCI_BAR_MEM_64          0x04u
#define PCI_BAR_MEM_ADDR_MASK   0xfffffff0u

typedef struct {
    editek_ahci_controller_t *out;
    int found;
} ahci_search_t;

static int visit_ahci(void *context, const editek_pci_device_t *device) {
    ahci_search_t *search = (ahci_search_t *)context;
    if (!search || !search->out || !device || search->found) return 0;

    if (device->class_code != PCI_CLASS_MASS_STORAGE ||
        device->subclass != PCI_SUBCLASS_SATA ||
        device->programming_interface != PCI_PROGIF_AHCI)
        return 0;

    /* AHCI's ABAR is BAR5. It must be a non-zero memory BAR. BAR5 cannot
       legally begin a 64-bit BAR because there is no following BAR slot. */
    uint32_t bar = device->bars[5];
    if (!bar || (bar & PCI_BAR_IO)) return 0;
    uint32_t type = bar & PCI_BAR_MEM_TYPE_MASK;
    if (type != PCI_BAR_MEM_32) return 0;

    uint64_t base = (uint64_t)(bar & PCI_BAR_MEM_ADDR_MASK);
    if (!base) return 0;

    search->out->bus = device->bus;
    search->out->device = device->device;
    search->out->function = device->function;
    search->out->vendor_id = device->vendor_id;
    search->out->device_id = device->device_id;
    search->out->abar_physical = base;
    search->found = 1;
    return 1;
}

int editek_ahci_find_controller(editek_pci_read_fn read_config,
                                void *read_context,
                                editek_ahci_controller_t *out) {
    if (!read_config || !out) return 0;
    out->bus = 0;
    out->device = 0;
    out->function = 0;
    out->vendor_id = 0;
    out->device_id = 0;
    out->abar_physical = 0;

    ahci_search_t search = { out, 0 };
    (void)editek_pci_enumerate(read_config, read_context, visit_ahci, &search);
    return search.found;
}

static uint32_t hardware_config_read(void *context, uint8_t bus,
                                     uint8_t device, uint8_t function,
                                     uint8_t offset) {
    (void)context;
    return editek_pci_config_read32(bus, device, function, offset);
}

int editek_ahci_probe(editek_ahci_controller_t *out) {
    return editek_ahci_find_controller(hardware_config_read, NULL, out);
}
