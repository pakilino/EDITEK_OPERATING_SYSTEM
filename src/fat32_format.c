#include "fat32_format.h"

#include <stddef.h>
#include <stdint.h>

#define FAT32_FMT_SECTOR_SIZE 512u
#define FAT32_FMT_RESERVED 32u
#define FAT32_FMT_FATS 2u
#define FAT32_FMT_SPC 8u
#define FAT32_FMT_ROOT_CLUSTER 2u
#define FAT32_FMT_MIN_CLUSTERS 65525u
#define FAT32_FMT_MAX_CLUSTERS 0x0FFFFFF5u

static void format_zero(void *destination, size_t size) {
    uint8_t *bytes = (uint8_t *)destination;
    for (size_t i = 0; i < size; ++i) bytes[i] = 0;
}
static void format_copy(void *destination, const void *source, size_t size) {
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    for (size_t i = 0; i < size; ++i) out[i] = in[i];
}
static int format_equal(const void *left, const void *right, size_t size) {
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    for (size_t i = 0; i < size; ++i) if (a[i] != b[i]) return 0;
    return 1;
}

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int write_one(block_device_t *d, uint64_t lba,
                     const uint8_t sector[FAT32_FMT_SECTOR_SIZE]) {
    return blockdev_write(d, lba, 1u, sector);
}
static int verify_one(block_device_t *d, uint64_t lba,
                      const uint8_t expected[FAT32_FMT_SECTOR_SIZE]) {
    uint8_t actual[FAT32_FMT_SECTOR_SIZE] __attribute__((aligned(2)));
    return blockdev_read(d, lba, 1u, actual) &&
           format_equal(actual, expected, sizeof(actual));
}
static void make_fsinfo(uint8_t sector[512], uint32_t free_clusters) {
    format_zero(sector, 512u);
    put32(sector, 0x41615252u);
    put32(sector + 484u, 0x61417272u);
    put32(sector + 488u, free_clusters);
    put32(sector + 492u, 3u);
    put32(sector + 508u, 0xAA550000u);
}
static void make_boot(uint8_t sector[512], uint32_t total,
                      uint32_t fat_sectors, uint32_t volume_id) {
    format_zero(sector, 512u);
    sector[0] = 0xEBu; sector[1] = 0x58u; sector[2] = 0x90u;
    format_copy(sector + 3u, "EDITEK  ", 8u);
    put16(sector + 11u, 512u);
    sector[13] = FAT32_FMT_SPC;
    put16(sector + 14u, FAT32_FMT_RESERVED);
    sector[16] = FAT32_FMT_FATS;
    put16(sector + 17u, 0u);
    put16(sector + 19u, 0u);
    sector[21] = 0xF8u;
    put16(sector + 22u, 0u);
    put16(sector + 24u, 63u);
    put16(sector + 26u, 255u);
    put32(sector + 28u, 0u);
    put32(sector + 32u, total);
    put32(sector + 36u, fat_sectors);
    put16(sector + 40u, 0u);
    put16(sector + 42u, 0u);
    put32(sector + 44u, FAT32_FMT_ROOT_CLUSTER);
    put16(sector + 48u, 1u);
    put16(sector + 50u, 6u);
    sector[64] = 0x80u;
    sector[66] = 0x29u;
    put32(sector + 67u, volume_id);
    format_copy(sector + 71u, "EDITEK     ", 11u);
    format_copy(sector + 82u, "FAT32   ", 8u);
    sector[510] = 0x55u; sector[511] = 0xAAu;
}
static int compute_geometry(uint64_t sectors, uint32_t *fat_sectors,
                            uint32_t *clusters) {
    uint64_t fat = 1u;
    if (sectors > UINT32_MAX || sectors <= FAT32_FMT_RESERVED) return 0;
    for (unsigned i = 0; i < 16u; ++i) {
        uint64_t overhead = FAT32_FMT_RESERVED + FAT32_FMT_FATS * fat;
        if (overhead >= sectors) return 0;
        uint64_t count = (sectors - overhead) / FAT32_FMT_SPC;
        uint64_t needed = ((count + 2u) * 4u + 511u) / 512u;
        if (needed == fat) {
            if (count < FAT32_FMT_MIN_CLUSTERS ||
                count > FAT32_FMT_MAX_CLUSTERS || needed > UINT32_MAX)
                return 0;
            *fat_sectors = (uint32_t)needed;
            *clusters = (uint32_t)count;
            return 1;
        }
        fat = needed;
    }
    return 0;
}

int editek_fat32_format(block_device_t *partition, uint32_t volume_id) {
    uint32_t fat_sectors = 0u, clusters = 0u;
    uint64_t first_fat, first_data, second_fat;
    uint8_t zero[512] __attribute__((aligned(2))) = {0};
    uint8_t sector[512] __attribute__((aligned(2)));
    uint8_t boot[512] __attribute__((aligned(2)));
    uint8_t fsinfo[512] __attribute__((aligned(2)));

    if (!partition || !partition->read || !partition->write ||
        !partition->flush || !volume_id ||
        !compute_geometry(partition->sector_count, &fat_sectors, &clusters))
        return 0;

    first_fat = FAT32_FMT_RESERVED;
    second_fat = first_fat + fat_sectors;
    first_data = second_fat + fat_sectors;
    if (first_data >= partition->sector_count ||
        (uint64_t)clusters * FAT32_FMT_SPC >
            partition->sector_count - first_data)
        return 0;

    /* Invalidate the previous filesystem before changing its metadata. */
    if (!write_one(partition, 0u, zero) || !blockdev_flush(partition))
        return 0;

    /* Initialize both FAT copies fully; stale allocation bits must not survive. */
    for (uint32_t i = 0; i < fat_sectors; ++i) {
        if (!write_one(partition, first_fat + i, zero) ||
            !write_one(partition, second_fat + i, zero))
            return 0;
    }

    format_zero(sector, sizeof(sector));
    put32(sector, 0x0FFFFFF8u);
    put32(sector + 4u, 0xFFFFFFFFu);
    put32(sector + 8u, 0x0FFFFFFFu);
    if (!write_one(partition, first_fat, sector) ||
        !write_one(partition, second_fat, sector))
        return 0;

    /* The root directory is cluster 2; initialize every sector in the cluster. */
    for (uint32_t i = 0; i < FAT32_FMT_SPC; ++i)
        if (!write_one(partition, first_data + i, zero)) return 0;

    /* FAT volume-label entry in the root directory. */
    format_zero(sector, sizeof(sector));
    format_copy(sector, "EDITEK     ", 11u);
    sector[11] = 0x08u;
    if (!write_one(partition, first_data, sector)) return 0;

    make_fsinfo(fsinfo, clusters - 1u);
    make_boot(boot, (uint32_t)partition->sector_count, fat_sectors, volume_id);

    /* Primary and backup FSInfo/boot sectors are written before boot activation. */
    if (!write_one(partition, 1u, fsinfo) ||
        !write_one(partition, 7u, fsinfo) ||
        !write_one(partition, 6u, boot) ||
        !blockdev_flush(partition))
        return 0;

    /* Primary boot sector is the commit point: write it last. If the commit
       write/flush reports failure, make a best-effort attempt to invalidate it
       again so callers do not mistake an uncertain format for a valid volume. */
    if (!write_one(partition, 0u, boot) || !blockdev_flush(partition)) {
        (void)write_one(partition, 0u, zero);
        (void)blockdev_flush(partition);
        return 0;
    }

    if (!verify_one(partition, 0u, boot) ||
        !verify_one(partition, 1u, fsinfo) ||
        !verify_one(partition, 6u, boot) ||
        !verify_one(partition, 7u, fsinfo))
        return 0;

    /* Verify both FAT headers and root directory label. */
    if (!blockdev_read(partition, first_fat, 1u, sector) ||
        get32(sector) != 0x0FFFFFF8u ||
        get32(sector + 4u) != 0xFFFFFFFFu ||
        get32(sector + 8u) != 0x0FFFFFFFu ||
        !blockdev_read(partition, second_fat, 1u, sector) ||
        get32(sector) != 0x0FFFFFF8u ||
        get32(sector + 4u) != 0xFFFFFFFFu ||
        get32(sector + 8u) != 0x0FFFFFFFu ||
        !blockdev_read(partition, first_data, 1u, sector) ||
        !format_equal(sector, "EDITEK     ", 11u) || sector[11] != 0x08u)
        return 0;

    return 1;
}
