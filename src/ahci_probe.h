#ifndef EDITEK_AHCI_PROBE_H
#define EDITEK_AHCI_PROBE_H

#include "pci.h"

/* PCI identity and memory BAR for an AHCI (SATA) controller.
 * This is discovery metadata only; it does not claim that DMA I/O is ready.
 */
typedef struct {
    uint8_t bus;
    uint8_t device;
    uint8_t function;
    uint16_t vendor_id;
    uint16_t device_id;
    uint64_t abar_physical;
} editek_ahci_controller_t;

/* Find the first standards-classified AHCI controller using an injectable
 * PCI config reader. The BAR is validated but never mapped or modified.
 */
int editek_ahci_find_controller(editek_pci_read_fn read_config,
                                void *read_context,
                                editek_ahci_controller_t *out);

/* Hardware entry point for the kernel's legacy PCI configuration mechanism. */
int editek_ahci_probe(editek_ahci_controller_t *out);

#endif
