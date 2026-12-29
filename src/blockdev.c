#include "blockdev.h"

int blockdev_valid_range(const block_device_t *device, uint64_t lba, uint32_t count) {
    if (!device || !count || !device->sector_count) return 0;
    if (lba >= device->sector_count) return 0;
    return (uint64_t)count <= device->sector_count - lba;
}

int blockdev_read(block_device_t *device, uint64_t lba, uint32_t count, void *buffer) {
    if (!buffer || !blockdev_valid_range(device, lba, count) || !device->read) return 0;
    return device->read(device, lba, count, buffer);
}

int blockdev_write(block_device_t *device, uint64_t lba, uint32_t count, const void *buffer) {
    if (!buffer || !blockdev_valid_range(device, lba, count) || !device->write) return 0;
    return device->write(device, lba, count, buffer);
}

int blockdev_flush(block_device_t *device) {
    if (!device || !device->flush) return 0;
    return device->flush(device);
}
