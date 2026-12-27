#ifndef EDITEK_BLOCKDEV_H
#define EDITEK_BLOCKDEV_H

#include <stddef.h>
#include <stdint.h>

#define BLOCKDEV_SECTOR_SIZE 512u

typedef struct block_device block_device_t;

struct block_device {
    const char *name;
    uint64_t sector_count;
    int (*read)(block_device_t *device, uint64_t lba, uint32_t count, void *buffer);
    int (*write)(block_device_t *device, uint64_t lba, uint32_t count, const void *buffer);
    int (*flush)(block_device_t *device);
    void *context;
};

int blockdev_valid_range(const block_device_t *device, uint64_t lba, uint32_t count);
int blockdev_read(block_device_t *device, uint64_t lba, uint32_t count, void *buffer);
int blockdev_write(block_device_t *device, uint64_t lba, uint32_t count, const void *buffer);
int blockdev_flush(block_device_t *device);

#endif
