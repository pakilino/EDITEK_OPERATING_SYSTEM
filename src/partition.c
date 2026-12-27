#include "partition.h"

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

size_t partition_scan_mbr(block_device_t *disk,
                          mbr_partition_t *partitions, size_t capacity) {
    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!disk || !partitions || !capacity || !blockdev_read(disk, 0, 1, sector))
        return 0;
    if (sector[510] != 0x55u || sector[511] != 0xAAu) return 0;

    size_t found = 0;
    for (size_t i = 0; i < MBR_PRIMARY_PARTITIONS && found < capacity; ++i) {
        const uint8_t *entry = &sector[446u + i * 16u];
        uint8_t type = entry[4];
        uint64_t start = read_le32(entry + 8);
        uint64_t count = read_le32(entry + 12);
        if (!type && !count) continue;
        if (!type || !count || type == 0x05u || type == 0x0Fu || type == 0x85u)
            continue;
        if (start == 0 || start >= disk->sector_count ||
            count > disk->sector_count - start) return 0;
        for (size_t j = 0; j < found; ++j) {
            uint64_t other_start = partitions[j].start_lba;
            uint64_t other_count = partitions[j].sector_count;
            if (start < other_start + other_count &&
                other_start < start + count) return 0;
        }
        partitions[found].type = type;
        partitions[found].start_lba = start;
        partitions[found].sector_count = count;
        ++found;
    }
    return found;
}

static int partition_read(block_device_t *device, uint64_t lba,
                          uint32_t count, void *buffer) {
    partition_blockdev_t *view = (partition_blockdev_t *)device->context;
    if (!view || !count || lba >= view->sector_count ||
        count > view->sector_count - lba) return 0;
    return blockdev_read(view->parent, view->start_lba + lba, count, buffer);
}

static int partition_write(block_device_t *device, uint64_t lba,
                           uint32_t count, const void *buffer) {
    partition_blockdev_t *view = (partition_blockdev_t *)device->context;
    if (!view || !count || lba >= view->sector_count ||
        count > view->sector_count - lba) return 0;
    return blockdev_write(view->parent, view->start_lba + lba, count, buffer);
}

static int partition_flush(block_device_t *device) {
    partition_blockdev_t *view = (partition_blockdev_t *)device->context;
    return view && blockdev_flush(view->parent);
}

int partition_view_init(partition_blockdev_t *view, block_device_t *parent,
                        uint64_t start_lba, uint64_t sector_count) {
    if (!view || !parent || !sector_count || start_lba == 0 ||
        start_lba >= parent->sector_count ||
        sector_count > parent->sector_count - start_lba ||
        !parent->read || !parent->write || !parent->flush) return 0;
    view->parent = parent;
    view->start_lba = start_lba;
    view->sector_count = sector_count;
    view->device.name = "partition";
    view->device.sector_count = sector_count;
    view->device.read = partition_read;
    view->device.write = partition_write;
    view->device.flush = partition_flush;
    view->device.context = view;
    return 1;
}
