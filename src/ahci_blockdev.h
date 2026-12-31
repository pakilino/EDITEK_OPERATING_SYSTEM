#ifndef EDITEK_AHCI_BLOCKDEV_H
#define EDITEK_AHCI_BLOCKDEV_H

#include "ahci_dma.h"
#include "blockdev.h"

typedef struct {
    editek_ahci_port_mmio_ops_t port_ops;
    unsigned port;
    editek_ahci_port_dma_resources_t *resources;
    uint64_t sector_count;
    uint8_t flush_command;
    uint8_t writable;
    uint32_t busy;
    uint32_t failed;
} editek_ahci_blockdev_context_t;

/* Register one identified LBA48 SATA disk with the common block-device API.
   writable must be false when write-cache persistence cannot be guaranteed. */
int editek_ahci_blockdev_init(
    block_device_t *device, editek_ahci_blockdev_context_t *context,
    const char *name, const editek_ahci_port_mmio_ops_t *port_ops,
    unsigned port, editek_ahci_port_dma_resources_t *resources,
    uint64_t sector_count, uint8_t flush_command, int writable);

#endif
