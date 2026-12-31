#include "ahci_blockdev.h"

static int ahci_blockdev_lock(editek_ahci_blockdev_context_t *context) {
    return __sync_lock_test_and_set(&context->busy, 1u) == 0u;
}

static void ahci_blockdev_unlock(editek_ahci_blockdev_context_t *context) {
    __sync_lock_release(&context->busy);
}

static int ahci_blockdev_transfer(block_device_t *device, uint64_t lba,
                                  uint32_t count, void *buffer, int write) {
    if (!device || !buffer || !blockdev_valid_range(device, lba, count))
        return 0;
    editek_ahci_blockdev_context_t *context =
        (editek_ahci_blockdev_context_t *)device->context;
    if (!context || !ahci_blockdev_lock(context)) return 0;
    if (context->failed || (write && !context->writable)) {
        ahci_blockdev_unlock(context);
        return 0;
    }

    uint8_t *bytes = (uint8_t *)buffer;
    uint32_t remaining = count;
    while (remaining) {
        uint32_t batch = remaining > EDI_AHCI_DMA_MAX_SECTORS_PER_COMMAND
            ? EDI_AHCI_DMA_MAX_SECTORS_PER_COMMAND : remaining;
        editek_ahci_dma_command_status_t status =
            editek_ahci_dma_read_write(
                &context->port_ops, context->port, context->resources,
                lba, batch, bytes, write, 1000000u);
        if (status != EDI_AHCI_DMA_COMMAND_OK) {
            /* A timeout may leave slot zero active; never reuse its DMA memory. */
            context->failed = 1u;
            ahci_blockdev_unlock(context);
            return 0;
        }
        uint32_t transferred = batch * BLOCKDEV_SECTOR_SIZE;
        bytes += transferred;
        lba += batch;
        remaining -= batch;
    }
    ahci_blockdev_unlock(context);
    return 1;
}

static int ahci_blockdev_read(block_device_t *device, uint64_t lba,
                              uint32_t count, void *buffer) {
    return ahci_blockdev_transfer(device, lba, count, buffer, 0);
}

static int ahci_blockdev_write(block_device_t *device, uint64_t lba,
                               uint32_t count, const void *buffer) {
    return ahci_blockdev_transfer(device, lba, count, (void *)buffer, 1);
}

static int ahci_blockdev_flush(block_device_t *device) {
    if (!device) return 0;
    editek_ahci_blockdev_context_t *context =
        (editek_ahci_blockdev_context_t *)device->context;
    if (!context || !ahci_blockdev_lock(context)) return 0;
    if (context->failed) {
        ahci_blockdev_unlock(context);
        return 0;
    }
    if (!context->flush_command) {
        ahci_blockdev_unlock(context);
        return 1;
    }
    editek_ahci_dma_command_status_t status = editek_ahci_dma_flush(
        &context->port_ops, context->port, context->resources,
        context->flush_command, 1000000u);
    if (status != EDI_AHCI_DMA_COMMAND_OK) context->failed = 1u;
    ahci_blockdev_unlock(context);
    return status == EDI_AHCI_DMA_COMMAND_OK;
}

int editek_ahci_blockdev_init(
    block_device_t *device, editek_ahci_blockdev_context_t *context,
    const char *name, const editek_ahci_port_mmio_ops_t *port_ops,
    unsigned port, editek_ahci_port_dma_resources_t *resources,
    uint64_t sector_count, uint8_t flush_command, int writable) {
    if (!device || !context || !name || !port_ops ||
        !port_ops->read32 || !port_ops->write32 || port >= 32u ||
        !resources || !resources->command_list ||
        !resources->command_tables || !resources->data_buffer ||
        !sector_count || sector_count > 0x0001000000000000ull ||
        (flush_command && flush_command != EDI_AHCI_CMD_FLUSH_CACHE &&
         flush_command != EDI_AHCI_CMD_FLUSH_CACHE_EXT))
        return 0;

    *context = (editek_ahci_blockdev_context_t){0};
    context->port_ops = *port_ops;
    context->port = port;
    context->resources = resources;
    context->sector_count = sector_count;
    context->flush_command = flush_command;
    context->writable = writable != 0;

    device->name = name;
    device->sector_count = sector_count;
    device->read = ahci_blockdev_read;
    device->write = context->writable ? ahci_blockdev_write : NULL;
    device->flush = ahci_blockdev_flush;
    device->context = context;
    return 1;
}
