#ifndef EDITEK_PARTITION_H
#define EDITEK_PARTITION_H

#include <stddef.h>
#include <stdint.h>
#include "blockdev.h"

#define MBR_PRIMARY_PARTITIONS 4u

typedef struct {
    uint8_t type;
    uint64_t start_lba;
    uint64_t sector_count;
} mbr_partition_t;

typedef struct {
    block_device_t device;
    block_device_t *parent;
    uint64_t start_lba;
    uint64_t sector_count;
} partition_blockdev_t;

/* Reads and validates the four primary MBR entries. GPT is handled separately. */
size_t partition_scan_mbr(block_device_t *disk,
                          mbr_partition_t *partitions, size_t capacity);

/* Creates a bounded block-device view; writes cannot escape the partition. */
int partition_view_init(partition_blockdev_t *view, block_device_t *parent,
                        uint64_t start_lba, uint64_t sector_count);

#endif
