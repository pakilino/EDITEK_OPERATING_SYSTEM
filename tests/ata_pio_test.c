#include "ata_pio.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static void test_lba28_ranges(void) {
    assert(ata_pio_lba28_range_valid(0u, 1u, 1u));
    assert(ata_pio_lba28_range_valid(10u, 4u, 14u));
    assert(ata_pio_lba28_range_valid(ATA_PIO_LBA28_SECTOR_LIMIT - 1u,
                                    1u, ATA_PIO_LBA28_SECTOR_LIMIT));
    assert(ata_pio_lba28_range_valid(ATA_PIO_LBA28_SECTOR_LIMIT - 255u,
                                    255u, ATA_PIO_LBA28_SECTOR_LIMIT));

    assert(!ata_pio_lba28_range_valid(0u, 0u, 1u));
    assert(!ata_pio_lba28_range_valid(1u, 1u, 1u));
    assert(!ata_pio_lba28_range_valid(10u, 5u, 14u));
    assert(!ata_pio_lba28_range_valid(ATA_PIO_LBA28_SECTOR_LIMIT,
                                      1u, ATA_PIO_LBA28_SECTOR_LIMIT + 1u));
    assert(!ata_pio_lba28_range_valid(ATA_PIO_LBA28_SECTOR_LIMIT - 1u,
                                      2u, ATA_PIO_LBA28_SECTOR_LIMIT + 1u));
}

static void test_lba48_ranges(void) {
    const uint64_t limit = 0x0001000000000000ULL;
    assert(ata_pio_lba48_range_valid(0u, 1u, 1u));
    assert(ata_pio_lba48_range_valid(limit - 1u, 1u, limit));
    assert(ata_pio_lba48_range_valid(limit - 255u, 255u, limit));
    assert(!ata_pio_lba48_range_valid(0u, 0u, 1u));
    assert(!ata_pio_lba48_range_valid(1u, 1u, 1u));
    assert(!ata_pio_lba48_range_valid(limit, 1u, limit + 1u));
    assert(!ata_pio_lba48_range_valid(limit - 1u, 2u, limit));
    assert(!ata_pio_lba48_range_valid(limit - 1u, 2u, limit + 1u));
}

static void test_identify_flush_capabilities(void) {
    /* Word 83 validity gates both standard and extended flush commands. */
    assert(ata_pio_identify_flush_supported(0x5000u, 0));
    assert(!ata_pio_identify_flush_ext_supported(0x5000u, 0));
    assert(ata_pio_identify_flush_ext_supported(0x6000u, 1));
    assert(ata_pio_identify_flush_supported(0x6000u, 1));
    assert(!ata_pio_identify_flush_supported(0xA000u, 1));
    assert(!ata_pio_identify_flush_supported(0x4000u, 1));
    assert(!ata_pio_identify_flush_ext_supported(0x6000u, 0));

    /* An enabled or ambiguously enabled write cache needs a flush command. */
    assert(!ata_pio_identify_write_cache_may_be_enabled(0u, 0u, 0u));
    assert(!ata_pio_identify_write_cache_may_be_enabled(0x0020u, 0u, 0x4000u));
    assert(ata_pio_identify_write_cache_may_be_enabled(0x0020u, 0x0020u, 0x4000u));
    assert(!ata_pio_identify_write_cache_may_be_enabled(0x0020u, 0u, 0x4000u));
    assert(ata_pio_identify_write_cache_may_be_enabled(0x0020u, 0u, 0u));
}

static void test_identify_lba48_capacity(void) {
    assert(!ata_pio_identify_lba48_capacity_valid(0u));
    assert(ata_pio_identify_lba48_capacity_valid(1u));
    assert(ata_pio_identify_lba48_capacity_valid(
        ATA_PIO_LBA48_SECTOR_LIMIT));
    assert(!ata_pio_identify_lba48_capacity_valid(
        ATA_PIO_LBA48_SECTOR_LIMIT + 1u));
    assert(!ata_pio_identify_lba48_capacity_valid(UINT64_MAX));
}

static void test_identify_logical_sector_size(void) {
    /* Invalid word 106 and legacy 512-byte sectors use ATA's default size. */
    assert(ata_pio_identify_512byte_sectors_valid(0u, 0u, 0u));
    assert(ata_pio_identify_512byte_sectors_valid(0x8000u, 0u, 0u));
    assert(ata_pio_identify_512byte_sectors_valid(0x4000u, 0u, 0u));
    assert(ata_pio_identify_512byte_sectors_valid(0xD000u, 0u, 0u));

    /* An advertised extended logical sector is accepted only at 256 words. */
    assert(ata_pio_identify_512byte_sectors_valid(0x5000u, 256u, 0u));
    assert(!ata_pio_identify_512byte_sectors_valid(0x5000u, 512u, 0u));
    assert(!ata_pio_identify_512byte_sectors_valid(0x5000u, 0u, 1u));
}

int main(void) {
    test_lba28_ranges();
    test_lba48_ranges();
    test_identify_lba48_capacity();
    test_identify_flush_capabilities();
    test_identify_logical_sector_size();
    puts("ATA PIO bounds and IDENTIFY tests passed");
    return 0;
}
