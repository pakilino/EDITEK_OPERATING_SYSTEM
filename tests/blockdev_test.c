#include "blockdev.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static unsigned reads, writes, flushes;
static int mock_read(block_device_t *d, uint64_t lba, uint32_t count, void *buffer) {
    (void)d; (void)lba; (void)count; memset(buffer, 0x5A, count * BLOCKDEV_SECTOR_SIZE); ++reads; return 1;
}
static int mock_write(block_device_t *d, uint64_t lba, uint32_t count, const void *buffer) {
    (void)d; (void)lba; (void)count; (void)buffer; ++writes; return 1;
}
static int mock_flush(block_device_t *d) { (void)d; ++flushes; return 1; }

int main(void) {
    block_device_t d = {"mock", 128, mock_read, mock_write, mock_flush, 0};
    uint8_t sector[BLOCKDEV_SECTOR_SIZE];
    assert(blockdev_valid_range(&d, 0, 1));
    assert(blockdev_valid_range(&d, 127, 1));
    assert(!blockdev_valid_range(&d, 128, 1));
    assert(!blockdev_valid_range(&d, 127, 2));
    assert(!blockdev_valid_range(&d, UINT64_MAX, 2));
    assert(!blockdev_valid_range(&d, 0, 0));
    assert(blockdev_read(&d, 4, 1, sector));
    assert(sector[0] == 0x5A && sector[sizeof(sector)-1] == 0x5A);
    assert(blockdev_write(&d, 5, 1, sector));
    assert(blockdev_flush(&d));
    assert(reads == 1 && writes == 1 && flushes == 1);
    assert(!blockdev_read(&d, 128, 1, sector));
    assert(!blockdev_write(&d, 127, 2, sector));
    assert(!blockdev_read(&d, 0, 1, 0));
    return 0;
}
