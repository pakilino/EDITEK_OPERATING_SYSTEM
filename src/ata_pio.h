#ifndef EDITEK_ATA_PIO_H
#define EDITEK_ATA_PIO_H

#include "blockdev.h"

#define ATA_PIO_MAX_DEVICES 4
#define ATA_PIO_LBA28_SECTOR_LIMIT 0x10000000ULL

/* Validate a transfer against device capacity and LBA28 addressability. */
static inline int ata_pio_lba28_range_valid(uint64_t lba, uint32_t count,
                                            uint64_t sector_count) {
    return count && lba < sector_count && lba < ATA_PIO_LBA28_SECTOR_LIMIT &&
           (uint64_t)count <= sector_count - lba &&
           (uint64_t)count <= ATA_PIO_LBA28_SECTOR_LIMIT - lba;
}

/* Probe legacy ATA PIO channels and register detected LBA28 disks. */
size_t ata_pio_init(block_device_t *devices, size_t capacity);

#endif
