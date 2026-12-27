#ifndef EDITEK_BLOCK_H
#define EDITEK_BLOCK_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    void *context;
    uint64_t sector_count;
    uint32_t sector_size;
    int (*read)(void *context, uint64_t lba, uint32_t count, void *buffer);
    int (*write)(void *context, uint64_t lba, uint32_t count, const void *buffer);
} editek_block_device_t;

/* Bounds-checks requests before calling a registered driver. */
int editek_block_read(editek_block_device_t *device, uint64_t lba,
                      uint32_t count, void *buffer);
int editek_block_write(editek_block_device_t *device, uint64_t lba,
                       uint32_t count, const void *buffer);
#endif
