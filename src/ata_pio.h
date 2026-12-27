#ifndef EDITEK_ATA_PIO_H
#define EDITEK_ATA_PIO_H

#include "blockdev.h"

#define ATA_PIO_MAX_DEVICES 4

/* Probe legacy ATA PIO channels and register detected LBA28 disks. */
size_t ata_pio_init(block_device_t *devices, size_t capacity);

#endif
