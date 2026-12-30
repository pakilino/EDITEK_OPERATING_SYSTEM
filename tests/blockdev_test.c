#include "blockdev.h"
#include "ata_pio.h"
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

    /* LBA28 accepts the final addressable sector, but never wraps or
       exposes sectors beyond the command set's 28-bit address limit. */
    assert(ata_pio_lba28_range_valid(0, 1, 100));
    assert(ata_pio_lba28_range_valid(ATA_PIO_LBA28_SECTOR_LIMIT - 1, 1,
                                     ATA_PIO_LBA28_SECTOR_LIMIT));
    assert(!ata_pio_lba28_range_valid(ATA_PIO_LBA28_SECTOR_LIMIT, 1,
                                      ATA_PIO_LBA28_SECTOR_LIMIT + 1));
    assert(!ata_pio_lba28_range_valid(ATA_PIO_LBA28_SECTOR_LIMIT - 1, 2,
                                      ATA_PIO_LBA28_SECTOR_LIMIT + 1));
    assert(!ata_pio_lba28_range_valid(UINT64_MAX, 2, UINT64_MAX));
    assert(!ata_pio_lba28_range_valid(0, 0, 100));
    assert(ata_pio_lba28_range_valid(1000, 255, 2000));
    assert(!ata_pio_lba28_range_valid(1000, 255, 1254));

    /* LBA48 covers the full 48-bit address range without wrapping. */
    const uint64_t lba48_limit = 0x0001000000000000ULL;
    assert(ata_pio_lba48_range_valid(0u, 1u, 100u));
    assert(ata_pio_lba48_range_valid(lba48_limit - 1u, 1u,
                                     lba48_limit));
    assert(!ata_pio_lba48_range_valid(lba48_limit, 1u,
                                      lba48_limit + 1u));
    assert(!ata_pio_lba48_range_valid(lba48_limit - 1u, 2u,
                                      lba48_limit + 1u));
    assert(!ata_pio_lba48_range_valid(UINT64_MAX, 2u, UINT64_MAX));
    assert(!ata_pio_lba48_range_valid(0u, 0u, 100u));
    assert(ata_pio_lba48_range_valid(1ULL << 32, 65535u,
                                     lba48_limit));
    assert(!ata_pio_lba48_range_valid(lba48_limit - 1u, 2u,
                                      lba48_limit));

    /* LBA48 is advertised only when IDENTIFY word 83 is valid. */
    assert(ata_pio_identify_lba48_supported(0x4400u));
    assert(!ata_pio_identify_lba48_supported(0x8400u));
    assert(!ata_pio_identify_lba48_supported(0xC400u));
    assert(!ata_pio_identify_lba48_supported(0x0400u));
    assert(!ata_pio_identify_lba48_supported(0x4000u));
    assert(ata_pio_identify_lba48_sector_count(0x5678u, 0x1234u,
                                                0xABCDu, 0xEF01u) ==
           0xEF01ABCD12345678ULL);
    assert(ata_pio_identify_lba48_sector_count(0u, 0u, 0u, 0u) == 0u);

    /* IDENTIFY word 106 may advertise a non-512-byte logical sector. */
    assert(ata_pio_identify_512byte_sectors_valid(0, 0, 0));
    assert(ata_pio_identify_512byte_sectors_valid(0x4000u, 0, 0));
    assert(ata_pio_identify_512byte_sectors_valid(0x5000u, 256, 0));
    assert(!ata_pio_identify_512byte_sectors_valid(0x5000u, 2048, 0));
    assert(!ata_pio_identify_512byte_sectors_valid(0x5000u, 0, 1));
    assert(ata_pio_identify_512byte_sectors_valid(0x1000u, 2048, 0));
    assert(blockdev_read(&d, 4, 1, sector));
    assert(sector[0] == 0x5A && sector[sizeof(sector)-1] == 0x5A);
    assert(blockdev_write(&d, 5, 1, sector));
    assert(blockdev_flush(&d));
    assert(reads == 1 && writes == 1 && flushes == 1);
    assert(!blockdev_read(&d, 128, 1, sector));
    assert(!blockdev_write(&d, 127, 2, sector));
    assert(!blockdev_read(&d, 0, 1, 0));
    assert(!blockdev_write(&d, 0, 1, 0));
    assert(!blockdev_read(&d, 0, 0, sector));
    assert(!blockdev_write(&d, 0, 0, sector));
    /* Rejected requests must not reach the device callbacks. */
    assert(reads == 1 && writes == 1 && flushes == 1);
    return 0;
}
