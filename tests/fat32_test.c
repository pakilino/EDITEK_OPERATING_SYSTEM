#include "fat32.h"
#include "uefi_installer.h"
#include "partition.h"
#include "vfs.h"
#include "editekfs.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_SECTORS 128u
#define TEST_DISK_SECTORS 256u
static uint8_t disk[TEST_DISK_SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint8_t second_disk[TEST_DISK_SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint8_t large_text_payload[32768];
static uint8_t large_text_output[32768];
static uint64_t fail_write_lba = UINT64_MAX;
static long fail_write_after = -1;
static long write_attempt_count = 0;
static long fail_flush_after = -1;
static long flush_attempt_count = 0;

#define EDITEK_TEST_SECTORS 128u
static uint8_t editek_disk[EDITEK_TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];
static int editek_disk_read(block_device_t *device, uint64_t lba,
                            uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= EDITEK_TEST_SECTORS ||
        count > EDITEK_TEST_SECTORS - lba) return 0;
    memcpy(buffer, &editek_disk[lba][0],
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int editek_disk_write(block_device_t *device, uint64_t lba,
                             uint32_t count, const void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= EDITEK_TEST_SECTORS ||
        count > EDITEK_TEST_SECTORS - lba) return 0;
    memcpy(&editek_disk[lba][0], buffer,
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int editek_disk_flush(block_device_t *device) {
    (void)device;
    return 1;
}
void boot_diag(const char *message) { (void)message; }


static void put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
}
static void put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16); p[3] = (uint8_t)(value >> 24);
}
static int disk_read(block_device_t *device, uint64_t lba,
                     uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= TEST_DISK_SECTORS ||
        count > TEST_DISK_SECTORS - lba) return 0;
    memcpy(buffer, &disk[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int disk_write(block_device_t *device, uint64_t lba,
                      uint32_t count, const void *buffer) {
    (void)device;
    ++write_attempt_count;
    if (!buffer || !count || lba >= TEST_DISK_SECTORS ||
        count > TEST_DISK_SECTORS - lba || lba == fail_write_lba)
        return 0;
    if (fail_write_after > 0 && write_attempt_count == fail_write_after) {
        fail_write_after = -1; /* Fail exactly once so rollback can proceed. */
        return 0;
    }
    memcpy(&disk[lba][0], buffer, (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int disk_flush(block_device_t *device) {
    (void)device;
    ++flush_attempt_count;
    if (fail_flush_after > 0 && flush_attempt_count == fail_flush_after) {
        fail_flush_after = -1; /* Fail exactly once so cleanup can proceed. */
        return 0;
    }
    return 1;
}

static int second_disk_read(block_device_t *device, uint64_t lba,
                            uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= TEST_DISK_SECTORS ||
        count > TEST_DISK_SECTORS - lba) return 0;
    memcpy(buffer, &second_disk[lba][0],
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int second_disk_write(block_device_t *device, uint64_t lba,
                             uint32_t count, const void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= TEST_DISK_SECTORS ||
        count > TEST_DISK_SECTORS - lba) return 0;
    memcpy(&second_disk[lba][0], buffer,
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int second_disk_flush(block_device_t *device) {
    (void)device;
    return 1;
}

static void make_volume(void);

static void fat_entry(uint32_t cluster, uint32_t value) {
    put32(&disk[1][cluster * 4u], value);
}
static uint32_t fat_entry_value(uint32_t cluster) {
    uint32_t value = (uint32_t)disk[1][cluster * 4u] |
        ((uint32_t)disk[1][cluster * 4u + 1u] << 8) |
        ((uint32_t)disk[1][cluster * 4u + 2u] << 16) |
        ((uint32_t)disk[1][cluster * 4u + 3u] << 24);
    return value & 0x0FFFFFFFu;
}
static void fat_entry_copy(uint32_t copy, uint32_t cluster,
                           uint32_t value) {
    put32(&disk[1u + copy][cluster * 4u], value);
}

static int find_named_entry(const fat32_dirent_t *entries,
                             size_t count, const char *name,
                             fat32_dirent_t *found) {
    for (size_t i = 0; i < count; ++i) {
        size_t j = 0u;
        while (entries[i].name[j] && name[j]) {
            char a = entries[i].name[j], b = name[j];
            if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
            if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
            if (a != b) break;
            ++j;
        }
        if (!entries[i].name[j] && !name[j]) {
            if (found) {
                for (size_t k = 0; k <= FAT32_NAME_MAX; ++k)
                    found->name[k] = entries[i].name[k];
                found->attributes = entries[i].attributes;
                found->first_cluster = entries[i].first_cluster;
                found->size = entries[i].size;
                found->directory_sector = entries[i].directory_sector;
                found->directory_offset = entries[i].directory_offset;
                found->parent_cluster = entries[i].parent_cluster;
            }
            return 1;
        }
    }
    return 0;
}

static uint8_t short_checksum(const uint8_t *name) {
    uint8_t checksum = 0;
    for (size_t i = 0; i < 11u; ++i)
        checksum = (uint8_t)(((checksum & 1u) ? 0x80u : 0u) +
                             (checksum >> 1) + name[i]);
    return checksum;
}

static void set_lfn_entry(uint8_t *entry, uint8_t sequence, int last,
                          const char *name, size_t length,
                          uint8_t checksum) {
    static const uint8_t offsets[13] = {
        1u, 3u, 5u, 7u, 9u, 14u, 16u,
        18u, 20u, 22u, 24u, 28u, 30u
    };
    memset(entry, 0xFF, 32u);
    entry[0] = (uint8_t)(sequence | (last ? 0x40u : 0u));
    entry[11] = 0x0Fu;
    entry[12] = 0u;
    entry[13] = checksum;
    put16(entry + 26, 0u);
    size_t base = (size_t)(sequence - 1u) * 13u;
    for (size_t i = 0; i < 13u; ++i) {
        size_t position = base + i;
        uint16_t value = position < length
            ? (uint8_t)name[position]
            : (position == length ? 0u : 0xFFFFu);
        put16(entry + offsets[i], value);
    }
}

static void make_lfn_volume(void) {
    static const char long_name[] = "EDITEK INSTALLER.EDP";
    static const uint8_t short_name[11] = {
        'E','D','I','T','E','K','~','1','E','D','P'
    };
    make_volume();
    uint8_t *root = disk[2];
    memset(root, 0, BLOCKDEV_SECTOR_SIZE);
    uint8_t checksum = short_checksum(short_name);
    set_lfn_entry(root, 2u, 1, long_name, sizeof(long_name) - 1u,
                  checksum);
    set_lfn_entry(root + 32u, 1u, 0, long_name,
                  sizeof(long_name) - 1u, checksum);
    uint8_t *entry = root + 64u;
    memcpy(entry, short_name, sizeof(short_name));
    entry[11] = 0x20u;
    put16(entry + 20, 0u);
    put16(entry + 26, 3u);
    put32(entry + 28, 700u);
}

static void test_lfn_names(block_device_t *device) {
    static uint8_t recovered[700];
    fat32_fs_t fs = {0};
    fat32_dirent_t entries[4];
    size_t count = 0;

    make_lfn_volume();
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "EDITEK INSTALLER.EDP") == 0);
    assert(entries[0].size == 700u);
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));

    /* A checksum mismatch safely falls back to the short alias. */
    disk[2][13] ^= 0x01u;
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "EDITEK~1.EDP") == 0);

    /* Unsupported UTF-16 names are not mis-decoded as ASCII. */
    make_lfn_volume();
    put16(disk[2] + 1u, 0x03A9u);
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "EDITEK~1.EDP") == 0);
}

static void test_maximum_lfn_name_across_clusters(block_device_t *device) {
    static const uint8_t short_name[11] = {
        'L','O','N','G','N','A','~','1','T','X','T'
    };
    char expected[FAT32_NAME_MAX + 1u];
    fat32_fs_t fs = {0};
    fat32_dirent_t entries[2];
    size_t count = 0;

    make_volume();
    memset(disk[2], 0, BLOCKDEV_SECTOR_SIZE);
    memset(disk[5], 0, BLOCKDEV_SECTOR_SIZE);
    fat_entry(2u, 5u);
    fat_entry(5u, 0x0FFFFFFFu);
    for (size_t i = 0; i < FAT32_NAME_MAX; ++i)
        expected[i] = (char)('A' + (i % 26u));
    expected[FAT32_NAME_MAX] = 0;

    uint8_t checksum = short_checksum(short_name);
    for (uint8_t sequence = 20u; sequence > 0u; --sequence) {
        size_t index = 20u - sequence;
        size_t position = index * 32u;
        uint8_t *sector = position < BLOCKDEV_SECTOR_SIZE
            ? disk[2] : disk[5];
        size_t offset = position % BLOCKDEV_SECTOR_SIZE;
        set_lfn_entry(sector + offset, sequence, sequence == 20u,
                      expected, FAT32_NAME_MAX, checksum);
    }

    uint8_t *entry = disk[5] + 4u * 32u;
    memcpy(entry, short_name, sizeof(short_name));
    entry[11] = 0x20u;
    put16(entry + 20u, 0u);
    put16(entry + 26u, 0u);
    put32(entry + 28u, 0u);

    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, expected) == 0);
}

static void test_active_fat_selection(block_device_t *device) {
    make_volume();

    uint8_t root_sector[BLOCKDEV_SECTOR_SIZE];
    uint8_t first_data[BLOCKDEV_SECTOR_SIZE];
    uint8_t second_data[BLOCKDEV_SECTOR_SIZE];
    memcpy(root_sector, disk[2], sizeof(root_sector));
    memcpy(first_data, disk[3], sizeof(first_data));
    memcpy(second_data, disk[4], sizeof(second_data));

    /* Move the data region after two FAT copies. */
    memcpy(disk[3], root_sector, sizeof(root_sector));
    memcpy(disk[4], first_data, sizeof(first_data));
    memcpy(disk[5], second_data, sizeof(second_data));
    memset(disk[1], 0, BLOCKDEV_SECTOR_SIZE);
    memset(disk[2], 0, BLOCKDEV_SECTOR_SIZE);
    disk[0][16] = 2u;
    put16(disk[0] + 40, 0x0081u); /* Mirroring off; FAT 1 is active. */

    /* FAT 0 deliberately has a prematurely terminated file chain. */
    fat_entry_copy(0u, 2u, 0x0FFFFFFFu);
    fat_entry_copy(0u, 3u, 0x0FFFFFFFu);
    fat_entry_copy(1u, 2u, 0x0FFFFFFFu);
    fat_entry_copy(1u, 3u, 4u);
    fat_entry_copy(1u, 4u, 0x0FFFFFFFu);

    fat32_fs_t fs = {0};
    assert(fat32_mount(&fs, device));
    assert(fs.fat_count == 2u);
    assert(fs.active_fat == 1u);

    fat32_dirent_t entries[2];
    size_t count = 0;
    assert(fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 1u);
    uint8_t recovered[700];
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    for (unsigned i = 0; i < sizeof(recovered); ++i)
        assert(recovered[i] == (uint8_t)((i * 3u) & 0xFFu));

    /* With mirroring disabled, only the selected FAT is modified. */
    uint32_t allocated = 0u;
    assert(fat32_allocate_cluster(&fs, &allocated));
    assert(allocated == 5u);
    assert(disk[1][allocated * 4u] == 0u);
    assert(disk[2][allocated * 4u] == 0xFFu);
    assert(disk[2][allocated * 4u + 1u] == 0xFFu);
    assert(disk[2][allocated * 4u + 2u] == 0xFFu);
    assert(disk[2][allocated * 4u + 3u] == 0x0Fu);
    for (size_t i = 0; i < BLOCKDEV_SECTOR_SIZE; ++i)
        assert(disk[6][i] == 0u);

    /* An unavailable active FAT index must be rejected at mount time. */
    put16(disk[0] + 40, 0x0082u);
    fs.mounted = 0;
    assert(!fat32_mount(&fs, device));
}
static void make_volume(void) {
    memset(disk, 0, sizeof(disk));
    uint8_t *boot = disk[0];
    put16(boot + 11, 512u);
    boot[13] = 1u;
    put16(boot + 14, 1u);
    boot[16] = 1u;
    put16(boot + 17, 0u);
    put16(boot + 19, 0u);
    put16(boot + 22, 0u);
    put32(boot + 32, TEST_SECTORS);
    put32(boot + 36, 1u);
    put32(boot + 44, 2u);
    boot[510] = 0x55u; boot[511] = 0xAAu;

    fat_entry(2u, 0x0FFFFFFFu);
    fat_entry(3u, 4u);
    fat_entry(4u, 0x0FFFFFFFu);

    uint8_t *entry = disk[2];
    memcpy(entry, "APP     EDP", 11u);
    entry[11] = 0x20u;
    put16(entry + 20, 0u);
    put16(entry + 26, 3u);
    put32(entry + 28, 700u);

    for (unsigned i = 0; i < 512u; ++i)
        disk[3][i] = (uint8_t)((i * 3u) & 0xFFu);
    for (unsigned i = 0; i < 188u; ++i)
        disk[4][i] = (uint8_t)(((i + 512u) * 3u) & 0xFFu);
}


static void test_directory_paging(block_device_t *device) {
    static const uint32_t clusters[] = {2u, 5u, 6u, 7u, 8u};
    make_volume();
    fat_entry(2u, 5u);
    fat_entry(5u, 6u);
    fat_entry(6u, 7u);
    fat_entry(7u, 8u);
    fat_entry(8u, 0x0FFFFFFFu);

    /* Hidden/deleted slots must not consume visible page indexes. */
    unsigned visible = 0u;
    for (unsigned slot = 0; slot < 69u; ++slot) {
        uint8_t *entry = &disk[clusters[slot / 16u]][(slot % 16u) * 32u];
        memset(entry, 0, 32u);
        if (slot == 2u || slot == 33u) {
            entry[0] = 0xE5u;
            continue;
        }
        if (slot == 17u || slot == 48u) {
            memcpy(entry, "VOLUME     ", 11u);
            entry[11] = 0x08u;
            continue;
        }
        char name[12];
        int length = snprintf(name, sizeof(name), "F%07uTXT", visible);
        assert(length == 11);
        memcpy(entry, name, 11u);
        entry[11] = 0x20u;
        ++visible;
    }
    assert(visible == 65u);
    uint8_t *end = &disk[clusters[4]][(69u % 16u) * 32u];
    memset(end, 0, 32u);

    fat32_fs_t fs = {0};
    assert(fat32_mount(&fs, device));
    fat32_dirent_t page[64];
    size_t count = 0;
    int has_more = 0;
    assert(fat32_list_directory_page(&fs, fs.root_cluster, 0u,
                                     NULL, 0u, &count, &has_more));
    assert(count == 0u && has_more);
    assert(fat32_list_directory_page(&fs, fs.root_cluster, 0u,
                                     page, 64u, &count, &has_more));
    assert(count == 64u && has_more);
    assert(strcmp(page[0].name, "F0000000.TXT") == 0);
    assert(strcmp(page[63].name, "F0000063.TXT") == 0);
    assert(fat32_list_directory_page(&fs, fs.root_cluster, 64u,
                                     page, 64u, &count, &has_more));
    assert(count == 1u && !has_more);
    assert(strcmp(page[0].name, "F0000064.TXT") == 0);
}
static void test_nested_directory_listing(block_device_t *device) {
    make_volume();
    uint8_t *root = disk[2];
    uint8_t *folder = root + 32u;
    memset(folder, 0, 32u);
    memcpy(folder, "APPS       ", 11u);
    folder[11] = 0x10u;
    put16(folder + 20u, 0u);
    put16(folder + 26u, 5u);
    put32(folder + 28u, 0u);
    fat_entry(5u, 0x0FFFFFFFu);

    uint8_t *subdirectory = disk[5];
    memset(subdirectory, 0, BLOCKDEV_SECTOR_SIZE);
    memcpy(subdirectory, "NESTED  EDP", 11u);
    subdirectory[11] = 0x20u;
    put16(subdirectory + 20u, 0u);
    put16(subdirectory + 26u, 3u);
    put32(subdirectory + 28u, 700u);

    fat32_fs_t fs = {0};
    assert(fat32_mount(&fs, device));
    fat32_dirent_t entries[4];
    size_t count = 0;
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "APPS") == 0);
    assert((entries[1].attributes & 0x10u) != 0u);
    assert(entries[1].first_cluster == 5u);

    assert(fat32_list_directory(&fs, entries[1].first_cluster,
                                entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "NESTED.EDP") == 0);
    uint8_t recovered[700];
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    for (unsigned i = 0; i < sizeof(recovered); ++i)
        assert(recovered[i] == (uint8_t)((i * 3u) & 0xFFu));

    /* Offset reads must cross both sector and cluster boundaries safely. */
    uint8_t slice[4] = {0};
    assert(fat32_read_file(&fs, &entries[0], 510u, slice, sizeof(slice)));
    for (size_t i = 0; i < sizeof(slice); ++i)
        assert(slice[i] == (uint8_t)(((510u + i) * 3u) & 0xFFu));
    assert(fat32_read_file(&fs, &entries[0], 698u, slice, 2u));
    assert(slice[0] == (uint8_t)((698u * 3u) & 0xFFu));
    assert(slice[1] == (uint8_t)((699u * 3u) & 0xFFu));
    assert(!fat32_read_file(&fs, &entries[0], 699u, slice, 2u));

    count = 123u;
    assert(!fat32_list_directory(&fs, 1u, entries, 4u, &count));
    assert(count == 0u);
    count = 123u;
    assert(!fat32_list_directory(&fs, fs.max_cluster + 1u,
                                 entries, 4u, &count));
    assert(count == 0u);
    /* Directory entries must reference real clusters even when size is zero. */
    put16(root + 32u + 26u, 1u);
    assert(!fat32_list_root(&fs, entries, 4u, &count));
    put16(root + 32u + 26u, (uint16_t)(fs.max_cluster + 1u));
    assert(!fat32_list_root(&fs, entries, 4u, &count));

    count = 123u;
    assert(!fat32_list_directory(&fs, fs.root_cluster, 0, 4u, &count));
    assert(count == 0u);
    count = 123u;
    assert(!fat32_list_root(&fs, 0, 4u, &count));
    assert(count == 0u);

    fs.mounted = 0;
    count = 123u;
    assert(!fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 0u);
}

static void test_multi_cluster_directory_cycle(block_device_t *device) {
    make_volume();
    for (size_t offset = 0; offset < BLOCKDEV_SECTOR_SIZE; offset += 32u) {
        disk[2][offset] = 0xE5u;
        disk[5][offset] = 0xE5u;
    }
    fat_entry(2u, 5u);
    fat_entry(5u, 2u);

    fat32_fs_t fs = {0};
    fat32_dirent_t entries[4];
    size_t count = 99u;
    assert(fat32_mount(&fs, device));
    assert(!fat32_list_root(&fs, entries, 4u, &count));
}

static void test_partition_offset_mount(void) {
    make_volume();
    memmove(&disk[128][0], &disk[0][0],
            (size_t)TEST_SECTORS * BLOCKDEV_SECTOR_SIZE);
    memset(disk, 0, 128u * BLOCKDEV_SECTOR_SIZE);

    block_device_t parent = {
        "partition-parent", TEST_DISK_SECTORS,
        disk_read, disk_write, disk_flush, 0
    };
    partition_blockdev_t view = {0};
    assert(partition_view_init(&view, &parent, 128u, TEST_SECTORS));

    fat32_fs_t fs = {0};
    fat32_dirent_t entries[2];
    size_t count = 0u;
    uint8_t recovered[700];
    assert(fat32_mount(&fs, &view.device));
    assert(fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 1u && entries[0].size == sizeof(recovered));
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    for (size_t i = 0; i < sizeof(recovered); ++i)
        assert(recovered[i] == (uint8_t)((i * 3u) & 0xFFu));

    uint8_t replacement[600], rewritten[600];
    for (size_t i = 0; i < sizeof(replacement); ++i)
        replacement[i] = (uint8_t)(0xA5u ^ (i * 7u));
    assert(fat32_write_file(&fs, &entries[0], replacement,
                            sizeof(replacement)));
    assert(fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 1u && entries[0].size == sizeof(replacement));
    assert(fat32_read_file(&fs, &entries[0], 0u, rewritten,
                           sizeof(rewritten)));
    assert(memcmp(replacement, rewritten, sizeof(replacement)) == 0);

    partition_blockdev_t read_only_view = {0};
    assert(partition_view_init_read_only(&read_only_view, &parent,
                                         128u, TEST_SECTORS));
    fat32_fs_t read_only_fs = {0};
    assert(fat32_mount(&read_only_fs, &read_only_view.device));
    assert(fat32_list_root(&read_only_fs, entries, 2u, &count));
    assert(fat32_read_file(&read_only_fs, &entries[0], 0u, rewritten,
                           sizeof(rewritten)));
    assert(memcmp(replacement, rewritten, sizeof(replacement)) == 0);
    assert(!fat32_write_file(&read_only_fs, &entries[0], replacement,
                             sizeof(replacement)));
    uint32_t allocated = 0xDEADBEEFu;
    assert(!fat32_allocate_cluster(&read_only_fs, &allocated));
    assert(allocated == 0xDEADBEEFu);
}

static void test_read_only_mount(block_device_t *device) {
    make_volume();
    block_device_t read_only = *device;
    read_only.write = 0;
    read_only.flush = 0;

    fat32_fs_t fs = {0};
    fat32_dirent_t entries[2];
    size_t count = 0;
    uint8_t recovered[700];

    assert(fat32_mount(&fs, &read_only));
    assert(fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 1u && entries[0].size == sizeof(recovered));
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    assert(!fat32_write_file(&fs, &entries[0], recovered,
                             sizeof(recovered)));
    uint32_t allocated = 0xDEADBEEFu;
    assert(!fat32_allocate_cluster(&fs, &allocated));
    assert(allocated == 0xDEADBEEFu);
}

static void test_in_place_file_write(block_device_t *device) {
    make_volume();
    test_directory_paging(device);
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t entries[4];
    size_t count = 0;
    uint8_t replacement_storage[601];
    uint8_t *replacement = replacement_storage + 1u;
    const size_t replacement_size = 600u;
    uint8_t recovered[600];

    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    for (size_t i = 0; i < replacement_size; ++i)
        replacement[i] = (uint8_t)(0xA5u ^ (i * 7u));
    assert(fat32_write_file(&fs, &entries[0], replacement,
                            replacement_size));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(entries[0].size == replacement_size);
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    assert(memcmp(replacement, recovered, replacement_size) == 0);

    /* A stale handle must not overwrite data after its directory entry changes. */
    uint8_t first_cluster_before[BLOCKDEV_SECTOR_SIZE];
    uint8_t second_cluster_before[BLOCKDEV_SECTOR_SIZE];
    memcpy(first_cluster_before, disk[3], sizeof(first_cluster_before));
    memcpy(second_cluster_before, disk[4], sizeof(second_cluster_before));
    fat32_dirent_t stale = entries[0];
    --stale.size;
    assert(!fat32_read_file(&fs, &stale, 0u, recovered, 1u));
    assert(!fat32_write_file(&fs, &stale, replacement,
                             replacement_size));
    stale = entries[0];
    stale.first_cluster = 4u;
    assert(!fat32_read_file(&fs, &stale, 0u, recovered, 1u));
    assert(!fat32_write_file(&fs, &stale, replacement,
                             replacement_size));
    assert(memcmp(first_cluster_before, disk[3],
                  sizeof(first_cluster_before)) == 0);
    assert(memcmp(second_cluster_before, disk[4],
                  sizeof(second_cluster_before)) == 0);

    fat32_dirent_t read_only = entries[0];
    read_only.attributes |= 0x01u;
    assert(!fat32_write_file(&fs, &read_only, replacement,
                             replacement_size));
    /* The writer now grows chains; only lengths beyond FAT32's size field fail. */
    assert(!fat32_write_file(&fs, &entries[0], replacement,
                             (size_t)UINT32_MAX + 1u));

    /* Reject forged directory metadata before touching boot/FAT sectors. */
    uint8_t boot_before[BLOCKDEV_SECTOR_SIZE];
    uint8_t fat_before[BLOCKDEV_SECTOR_SIZE];
    memcpy(boot_before, disk[0], sizeof(boot_before));
    memcpy(fat_before, disk[1], sizeof(fat_before));
    fat32_dirent_t forged = entries[0];
    forged.directory_sector = 1u; /* FAT sector, not a directory sector. */
    assert(!fat32_write_file(&fs, &forged, replacement,
                             replacement_size));
    forged = entries[0];
    forged.directory_offset = 1u; /* Not a 32-byte directory-entry boundary. */
    assert(!fat32_write_file(&fs, &forged, replacement,
                             replacement_size));
    assert(memcmp(boot_before, disk[0], sizeof(boot_before)) == 0);
    assert(memcmp(fat_before, disk[1], sizeof(fat_before)) == 0);

    /* A remount must observe the persisted directory size and data. */
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(entries[0].size == replacement_size);
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    assert(memcmp(replacement, recovered, replacement_size) == 0);

    /* A failed data flush must not publish the new file's cluster or size. */
    fat32_dirent_t pending = {0};
    uint8_t pending_payload[32];
    memset(pending_payload, 0x6Du, sizeof(pending_payload));
    assert(fat32_create_file(&fs, 0, "FLUSHFAIL.TXT", &pending));
    uint32_t free_clusters_before = 0u, free_clusters_after = 0u;
    assert(fat32_count_free_clusters(&fs, &free_clusters_before));
    fail_flush_after = flush_attempt_count + 3; /* zero, FAT, then file data */
    assert(!fat32_write_file(&fs, &pending, pending_payload,
                             sizeof(pending_payload)));
    assert(fail_flush_after == -1);
    assert(fat32_count_free_clusters(&fs, &free_clusters_after));
    assert(free_clusters_after == free_clusters_before);
    assert(fat32_list_root(&fs, entries, 4u, &count));
    size_t pending_index = count;
    for (size_t i = 0; i < count; ++i)
        if (strcmp(entries[i].name, "FLUSHFAIL.TXT") == 0)
            pending_index = i;
    assert(pending_index < count);
    assert(entries[pending_index].size == 0u);
    assert(entries[pending_index].first_cluster == 0u);
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    pending_index = count;
    for (size_t i = 0; i < count; ++i)
        if (strcmp(entries[i].name, "FLUSHFAIL.TXT") == 0)
            pending_index = i;
    assert(pending_index < count);
    assert(entries[pending_index].size == 0u);
    assert(entries[pending_index].first_cluster == 0u);
}

static void test_empty_file_cluster_validation(block_device_t *device) {
    fat32_fs_t fs = {0};
    fat32_dirent_t entries[2];
    size_t count = 0;
    uint8_t directory_before[BLOCKDEV_SECTOR_SIZE];

    make_volume();
    put16(disk[2] + 20u, 0u);
    put16(disk[2] + 26u, 1u);
    put32(disk[2] + 28u, 0u);
    assert(fat32_mount(&fs, device));
    assert(!fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 0u);
    fat32_dirent_t invalid_empty_file = {0};
    invalid_empty_file.attributes = 0x20u;
    invalid_empty_file.first_cluster = 1u;
    invalid_empty_file.directory_sector = 2u;
    invalid_empty_file.directory_offset = 0u;
    memcpy(directory_before, disk[2], sizeof(directory_before));
    assert(!fat32_write_file(&fs, &invalid_empty_file, 0, 0u));
    assert(memcmp(directory_before, disk[2], sizeof(directory_before)) == 0);

    make_volume();
    put16(disk[2] + 20u, 0u);
    put16(disk[2] + 26u, 128u);
    put32(disk[2] + 28u, 0u);
    assert(fat32_mount(&fs, device));
    count = 99u;
    assert(!fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 0u);

    /* Non-empty files cannot point to the reserved cluster-zero value. */
    make_volume();
    put16(disk[2] + 20u, 0u);
    put16(disk[2] + 26u, 0u);
    assert(fat32_mount(&fs, device));
    count = 99u;
    assert(!fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 0u);

    /* A valid empty file uses cluster zero and remains writable. */
    make_volume();
    put16(disk[2] + 20u, 0u);
    put16(disk[2] + 26u, 0u);
    put32(disk[2] + 28u, 0u);
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 1u && entries[0].first_cluster == 0u);
    uint8_t empty_byte = 0xA5u;
    assert(fat32_read_file(&fs, &entries[0], 0u, &empty_byte, 0u));
    assert(empty_byte == 0xA5u);
    assert(fat32_write_file(&fs, &entries[0], 0, 0u));
    assert(disk[2][28] == 0u && disk[2][29] == 0u &&
           disk[2][30] == 0u && disk[2][31] == 0u);
}


static void test_create_file(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t created = {0}, entries[4];
    size_t count = 0u;
    assert(fat32_mount(&fs, device));

    assert(fat32_create_file(&fs, 0, "BOOTX64.EFI",
                             &created));
    assert(strcmp(created.name, "BOOTX64.EFI") == 0);
    assert(created.attributes == 0x20u);
    assert(created.first_cluster == 0u && created.size == 0u);
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "BOOTX64.EFI") == 0);
    assert(entries[1].size == 0u);
    assert(!fat32_create_file(&fs, &entries[0], "BADPARENT.TXT",
                              &created));

    /* A second create must never replace the first file. */
    uint8_t before[BLOCKDEV_SECTOR_SIZE];
    memcpy(before, disk[2], sizeof(before));
    assert(!fat32_create_file(&fs, 0, "bootx64.efi",
                              &created));
    assert(memcmp(before, disk[2], sizeof(before)) == 0);

    /* Reject names that cannot be represented safely as 8.3 aliases. */
    assert(!fat32_create_file(&fs, 0, "../BOOT.EFI",
                              &created));
    assert(!fat32_create_file(&fs, 0, "TOO-LONG-NAME.EFI",
                              &created));
    assert(!fat32_create_file(&fs, 0, "BOOT.EFIF",
                              &created));
    assert(memcmp(before, disk[2], sizeof(before)) == 0);

    /* Read-only devices and failed directory writes cannot report success. */
    block_device_t read_only = *device;
    read_only.write = 0;
    read_only.flush = 0;
    fat32_fs_t ro_fs = {0};
    assert(fat32_mount(&ro_fs, &read_only));
    assert(!fat32_create_file(&ro_fs, 0, "READONLY.TXT",
                              &created));
    fail_write_lba = 2u;
    assert(!fat32_create_file(&fs, 0, "FAILED.TXT",
                              &created));
    fail_write_lba = UINT64_MAX;
    assert(memcmp(before, disk[2], sizeof(before)) == 0);

    /* Remount discovers the created empty file. */
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "BOOTX64.EFI") == 0);
}







static void test_fat32_free_cluster_count(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    uint32_t free_count = 0u;
    assert(fat32_mount(&fs, device));
    assert(fat32_count_free_clusters(&fs, &free_count));
    assert(free_count == fs.cluster_count - 3u);
    fat32_dirent_t directory;
    assert(fat32_create_directory(&fs, 0, "COUNT", &directory));
    assert(fat32_count_free_clusters(&fs, &free_count));
    assert(free_count == fs.cluster_count - 4u);
}

static void test_uefi_installer(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    uint8_t kernel[1200], bootloader[700], config[220];
    for (size_t i = 0; i < sizeof(kernel); ++i)
        kernel[i] = (uint8_t)((i * 3u + 17u) & 0xFFu);
    for (size_t i = 0; i < sizeof(bootloader); ++i)
        bootloader[i] = (uint8_t)((i * 7u + 29u) & 0xFFu);
    kernel[0] = 0x7Fu; kernel[1] = 'E'; kernel[2] = 'L'; kernel[3] = 'F';
    kernel[4] = 2u; kernel[5] = 1u; kernel[6] = 1u;
    kernel[18] = 62u; kernel[19] = 0u;
    bootloader[0] = 'M'; bootloader[1] = 'Z';
    bootloader[0x3Cu] = 0x80u;
    bootloader[0x3Du] = 0u; bootloader[0x3Eu] = 0u; bootloader[0x3Fu] = 0u;
    bootloader[0x80u] = 'P'; bootloader[0x81u] = 'E';
    bootloader[0x82u] = 0u; bootloader[0x83u] = 0u;
    bootloader[0x84u] = 0x64u; bootloader[0x85u] = 0x86u;
    bootloader[0x94u] = 0xF0u; bootloader[0x95u] = 0u;
    bootloader[0x98u] = 0x0Bu; bootloader[0x99u] = 0x02u;
    bootloader[0xDCu] = 10u; bootloader[0xDDu] = 0u;
    const char config_text[] =
        "timeout: 5\n"
        "default_entry: 1\n"
        "/EDITEK OS - Installed UEFI\n"
        "    protocol: limine\n"
        "    path: boot():/boot/EDITEK-K.ELF\n"
        "    cmdline: editek.mode=live\n";
    memcpy(config, config_text, sizeof(config_text));
    editek_uefi_install_payload_t payload = {
        kernel, sizeof(kernel), bootloader, sizeof(bootloader),
        config, sizeof(config_text)
    };
    assert(fat32_mount(&fs, device));
    uint8_t snapshot[sizeof(disk)];
    memcpy(snapshot, disk, sizeof(disk));
    assert(!editek_uefi_install(&fs, 0, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);
    uint8_t invalid_kernel[64] = {0};
    payload.kernel_data = invalid_kernel;
    payload.kernel_size = sizeof(invalid_kernel);
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);
    payload.kernel_data = kernel;
    payload.kernel_size = sizeof(kernel);
    uint8_t invalid_pe[64] = {0};
    payload.bootloader_data = invalid_pe;
    payload.bootloader_size = sizeof(invalid_pe);
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);
    payload.bootloader_data = bootloader;
    payload.bootloader_size = sizeof(bootloader);

    uint8_t wrong_subsystem[sizeof(bootloader)];
    memcpy(wrong_subsystem, bootloader, sizeof(wrong_subsystem));
    wrong_subsystem[0xDCu] = 3u; /* Windows console application. */
    payload.bootloader_data = wrong_subsystem;
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);

    uint8_t wrong_machine[sizeof(bootloader)];
    memcpy(wrong_machine, bootloader, sizeof(wrong_machine));
    wrong_machine[0x84u] = 0x4Cu; wrong_machine[0x85u] = 0x01u;
    payload.bootloader_data = wrong_machine;
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);

    uint8_t short_optional[sizeof(bootloader)];
    memcpy(short_optional, bootloader, sizeof(short_optional));
    short_optional[0x94u] = 26u; short_optional[0x95u] = 0u;
    payload.bootloader_data = short_optional;
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);

    uint8_t invalid_pe_offset[sizeof(bootloader)];
    memcpy(invalid_pe_offset, bootloader, sizeof(invalid_pe_offset));
    invalid_pe_offset[0x3Cu] = 0xF0u;
    invalid_pe_offset[0x3Du] = 0xFFu;
    invalid_pe_offset[0x3Eu] = 0xFFu;
    invalid_pe_offset[0x3Fu] = 0xFFu;
    payload.bootloader_data = invalid_pe_offset;
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);

    uint8_t oversized_optional[sizeof(bootloader)];
    memcpy(oversized_optional, bootloader, sizeof(oversized_optional));
    oversized_optional[0x94u] = 0xFFu;
    oversized_optional[0x95u] = 0xFFu;
    payload.bootloader_data = oversized_optional;
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);

    payload.bootloader_data = bootloader;
    const char invalid_config[] = "path: boot():/boot/WRONG.ELF\n";
    payload.config_data = invalid_config;
    payload.config_size = sizeof(invalid_config);
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);
    payload.config_data = config;
    payload.config_size = sizeof(config_text);

    /* A low-space ESP is rejected before creating directories or files. */
    make_volume();
    assert(fat32_mount(&fs, device));
    for (uint32_t cluster = 5u; cluster <= fs.max_cluster; ++cluster)
        fat_entry(cluster, 0x0FFFFFFFu);
    uint32_t free_clusters = 0u;
    assert(fat32_count_free_clusters(&fs, &free_clusters));
    assert(free_clusters == 0u);
    memcpy(snapshot, disk, sizeof(disk));
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(memcmp(snapshot, disk, sizeof(disk)) == 0);

    make_volume();
    assert(fat32_mount(&fs, device));
    assert(editek_uefi_install(&fs, 1, &payload));
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    fat32_dirent_t root[8], efi, editek, boot, efi_boot, files[8];
    size_t count = 0u;
    assert(fat32_list_root(&fs, root, 8u, &count));
    assert(find_named_entry(root, count, "EFI", &efi));
    assert(find_named_entry(root, count, "BOOT", &boot));
    assert(find_named_entry(root, count, "limine.conf", 0));
    assert(fat32_list_directory(&fs, efi.first_cluster, files, 8u, &count));
    assert(find_named_entry(files, count, "EDITEK", &editek));
    assert(find_named_entry(files, count, "BOOT", &efi_boot));
    assert(fat32_list_directory(&fs, efi_boot.first_cluster, files, 8u, &count));
    fat32_dirent_t fallback_file;
    assert(find_named_entry(files, count, "BOOTX64.EFI", &fallback_file));
    uint8_t recovered_fallback[sizeof(bootloader)];
    assert(fat32_read_file(&fs, &fallback_file, 0u, recovered_fallback,
                           sizeof(recovered_fallback)));
    assert(memcmp(recovered_fallback, bootloader, sizeof(bootloader)) == 0);
    assert(fat32_list_directory(&fs, editek.first_cluster, files, 8u, &count));
    fat32_dirent_t boot_file;
    assert(find_named_entry(files, count, "BOOTX64.EFI", &boot_file));
    uint8_t recovered_boot[sizeof(bootloader)];
    assert(fat32_read_file(&fs, &boot_file, 0u, recovered_boot,
                           sizeof(recovered_boot)));
    assert(memcmp(recovered_boot, bootloader, sizeof(bootloader)) == 0);
    assert(fat32_list_directory(&fs, boot.first_cluster, files, 8u, &count));
    fat32_dirent_t kernel_file;
    assert(find_named_entry(files, count, "EDITEK-K.ELF", &kernel_file));
    uint8_t recovered_kernel[sizeof(kernel)];
    assert(fat32_read_file(&fs, &kernel_file, 0u, recovered_kernel,
                           sizeof(recovered_kernel)));
    assert(memcmp(recovered_kernel, kernel, sizeof(kernel)) == 0);

    /* Reinstall refuses to replace existing EDITEK files. */
    uint8_t replacement[sizeof(bootloader)];
    memcpy(replacement, bootloader, sizeof(replacement));
    replacement[300u] ^= 0x5Au;
    payload.bootloader_data = replacement;
    assert(!editek_uefi_install(&fs, 1, &payload));
    assert(fat32_read_file(&fs, &boot_file, 0u, recovered_boot,
                           sizeof(recovered_boot)));
    assert(memcmp(recovered_boot, bootloader, sizeof(bootloader)) == 0);

    /* Preserve an existing standard fallback loader rather than overwrite it. */
    payload.bootloader_data = bootloader;
    make_volume();
    assert(fat32_mount(&fs, device));
    fat32_dirent_t preexisting_efi, preexisting_boot, preexisting_fallback;
    uint8_t existing_fallback_data[700];
    for (size_t i = 0u; i < sizeof(existing_fallback_data); ++i)
        existing_fallback_data[i] = (uint8_t)(i ^ 0xA5u);
    assert(fat32_create_directory(&fs, 0, "EFI", &preexisting_efi));
    assert(fat32_create_directory(&fs, &preexisting_efi, "BOOT",
                                  &preexisting_boot));
    assert(fat32_create_file(&fs, &preexisting_boot, "BOOTX64.EFI",
                             &preexisting_fallback));
    assert(fat32_write_file(&fs, &preexisting_fallback,
                            existing_fallback_data,
                            sizeof(existing_fallback_data)));
    assert(editek_uefi_install(&fs, 1, &payload));
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, root, 8u, &count));
    assert(find_named_entry(root, count, "EFI", &efi));
    assert(fat32_list_directory(&fs, efi.first_cluster, files, 8u, &count));
    assert(find_named_entry(files, count, "BOOT", &efi_boot));
    assert(fat32_list_directory(&fs, efi_boot.first_cluster, files, 8u, &count));
    assert(find_named_entry(files, count, "BOOTX64.EFI", &fallback_file));
    assert(fat32_read_file(&fs, &fallback_file, 0u, recovered_fallback,
                           sizeof(existing_fallback_data)));
    assert(memcmp(recovered_fallback, existing_fallback_data,
                  sizeof(existing_fallback_data)) == 0);

    uint32_t free_before = 0u, free_after = 0u;
    /* On failure, retain pre-existing EFI and BOOT directories while
       removing only the EDITEK subdirectories created by this transaction. */
    make_volume();
    assert(fat32_mount(&fs, device));
    assert(fat32_create_directory(&fs, 0, "EFI", &preexisting_efi));
    assert(fat32_create_directory(&fs, 0, "BOOT", &preexisting_boot));
    assert(fat32_count_free_clusters(&fs, &free_before));
    fail_write_lba = 12u; /* First bootloader data-cluster allocation. */
    assert(!editek_uefi_install(&fs, 1, &payload));
    fail_write_lba = UINT64_MAX;
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, root, 8u, &count));
    assert(find_named_entry(root, count, "EFI", &efi));
    assert(find_named_entry(root, count, "BOOT", &boot));
    assert(fat32_list_directory(&fs, efi.first_cluster, files, 8u, &count));
    assert(!find_named_entry(files, count, "EDITEK", 0));
    assert(!find_named_entry(files, count, "BOOT", 0));
    assert(fat32_list_directory(&fs, boot.first_cluster, files, 8u, &count));
    assert(count == 0u);
    assert(fat32_count_free_clusters(&fs, &free_after));
    assert(free_after == free_before);

    /* A failed first data-cluster write removes files and newly-created
       directories without retaining installer-owned clusters. */
    make_volume();
    assert(fat32_mount(&fs, device));
    assert(fat32_count_free_clusters(&fs, &free_before));
    fail_write_lba = 8u;
    payload.bootloader_data = bootloader;
    assert(!editek_uefi_install(&fs, 1, &payload));
    fail_write_lba = UINT64_MAX;
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, root, 8u, &count));
    assert(!find_named_entry(root, count, "limine.conf", 0));
    assert(!find_named_entry(root, count, "EFI", 0));
    assert(!find_named_entry(root, count, "BOOT", 0));
    assert(fat32_count_free_clusters(&fs, &free_after));
    assert(free_after == free_before);

    /* A failed bootloader write also removes the four created directories. */
    make_volume();
    assert(fat32_mount(&fs, device));
    assert(fat32_count_free_clusters(&fs, &free_before));
    fail_write_lba = 10u;
    assert(!editek_uefi_install(&fs, 1, &payload));
    fail_write_lba = UINT64_MAX;
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, root, 8u, &count));
    assert(!find_named_entry(root, count, "EFI", 0));
    assert(!find_named_entry(root, count, "BOOT", 0));
    assert(fat32_count_free_clusters(&fs, &free_after));
    assert(free_after == free_before);

    /* If config writing fails, copied files and created directories roll back. */
    make_volume();
    assert(fat32_mount(&fs, device));
    assert(fat32_count_free_clusters(&fs, &free_before));
    fail_write_lba = 13u;
    assert(!editek_uefi_install(&fs, 1, &payload));
    fail_write_lba = UINT64_MAX;
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, root, 8u, &count));
    assert(!find_named_entry(root, count, "limine.conf", 0));
    assert(!find_named_entry(root, count, "EFI", 0));
    assert(!find_named_entry(root, count, "BOOT", 0));
    assert(fat32_count_free_clusters(&fs, &free_after));
    assert(free_after == free_before);

    /* Sweep write-failure positions across the installer transaction. The
       injected failure is one-shot so rollback itself can complete. */
    for (long failure = 1; failure <= 64; ++failure) {
        make_volume();
        assert(fat32_mount(&fs, device));
        assert(fat32_count_free_clusters(&fs, &free_before));
        write_attempt_count = 0;
        fail_write_after = failure;
        int installed = editek_uefi_install(&fs, 1, &payload);
        fail_write_after = -1;
        if (installed) continue; /* Failure point was beyond this install. */

        fs.mounted = 0;
        assert(fat32_mount(&fs, device));
        assert(fat32_list_root(&fs, root, 8u, &count));
        assert(!find_named_entry(root, count, "limine.conf", 0));
        assert(!find_named_entry(root, count, "EFI", 0));
        assert(!find_named_entry(root, count, "BOOT", 0));
        uint32_t free_after_failure = 0u;
        assert(fat32_count_free_clusters(&fs, &free_after_failure));
        assert(free_after_failure == free_before);
    }
}

static void test_cross_volume_file_copy(block_device_t *source_device) {
    make_volume();
    memcpy(second_disk, disk, sizeof(disk));
    block_device_t destination_device = {
        "fat32-copy-destination", TEST_DISK_SECTORS,
        second_disk_read, second_disk_write, second_disk_flush, 0
    };
    fat32_fs_t source_fs = {0}, destination_fs = {0};
    fat32_dirent_t source_entries[4], destination_entries[4], copied;
    size_t source_count = 0u, destination_count = 0u;
    assert(fat32_mount(&source_fs, source_device));
    assert(fat32_mount(&destination_fs, &destination_device));
    assert(fat32_list_root(&source_fs, source_entries, 4u, &source_count));
    assert(source_count == 1u);
    assert(strcmp(source_entries[0].name, "APP.EDP") == 0);
    assert(fat32_copy_file(&source_fs, &source_entries[0],
                           &destination_fs, 0, "COPIED APP.EDP", &copied));
    assert(copied.size == source_entries[0].size);
    assert(copied.first_cluster >= 5u);

    assert(fat32_list_root(&destination_fs, destination_entries, 4u,
                           &destination_count));
    assert(destination_count == 2u);
    assert(find_named_entry(destination_entries, destination_count,
                            "COPIED APP.EDP", &copied));
    assert(copied.size == 700u);
    uint8_t original_data[700], copied_data[700];
    assert(fat32_read_file(&source_fs, &source_entries[0], 0u,
                           original_data, sizeof(original_data)));
    assert(fat32_read_file(&destination_fs, &copied, 0u,
                           copied_data, sizeof(copied_data)));
    assert(memcmp(original_data, copied_data, sizeof(original_data)) == 0);

    /* Copying leaves the source intact; the caller performs move/delete. */
    assert(fat32_list_root(&source_fs, source_entries, 4u, &source_count));
    assert(source_count == 1u);
    assert(strcmp(source_entries[0].name, "APP.EDP") == 0);

    /* Read-only destinations are rejected without changing the source. */
    block_device_t read_only = destination_device;
    read_only.write = 0;
    read_only.flush = 0;
    fat32_fs_t read_only_fs = {0};
    assert(fat32_mount(&read_only_fs, &read_only));
    assert(!fat32_copy_file(&source_fs, &source_entries[0],
                            &read_only_fs, 0, "READONLY COPY.TXT", &copied));
    assert(fat32_list_root(&source_fs, source_entries, 4u, &source_count));
    assert(source_count == 1u);

    /* Move semantics are copy-success followed by deletion of the source. */
    assert(fat32_delete_file(&source_fs, &source_entries[0]));
    assert(fat32_list_root(&source_fs, source_entries, 4u, &source_count));
    assert(source_count == 0u);
}

static void test_recursive_directory_copy_and_move(block_device_t *source_device) {
    make_volume();
    fat32_fs_t source_fs = {0};
    fat32_dirent_t source_directory, nested_directory;
    fat32_dirent_t file, entries[8], copied_directory, copied_nested;
    size_t count = 0u;
    const uint8_t root_payload[] = "root file payload";
    const uint8_t nested_payload[] = "nested file payload";

    assert(fat32_mount(&source_fs, source_device));
    assert(fat32_create_directory(&source_fs, 0, "SOURCE", &source_directory));
    assert(fat32_create_directory(&source_fs, &source_directory,
                                  "NESTED", &nested_directory));
    assert(fat32_create_file(&source_fs, &source_directory,
                             "ROOT.TXT", &file));
    assert(fat32_write_file(&source_fs, &file, root_payload,
                            sizeof(root_payload)));
    assert(fat32_create_file(&source_fs, &nested_directory,
                             "HELLO.TXT", &file));
    assert(fat32_write_file(&source_fs, &file, nested_payload,
                            sizeof(nested_payload)));
    /* Never allow a directory to be copied into its own descendant. */
    assert(!fat32_copy_directory(&source_fs, &source_directory,
                                 &source_fs, &nested_directory,
                                 "INVALID-COPY", &copied_directory));

    memcpy(second_disk, disk, sizeof(disk));
    block_device_t destination_device = {
        "fat32-tree-copy-destination", TEST_DISK_SECTORS,
        second_disk_read, second_disk_write, second_disk_flush, 0
    };
    fat32_fs_t destination_fs = {0};
    assert(fat32_mount(&destination_fs, &destination_device));
    assert(fat32_copy_directory(&source_fs, &source_directory,
                                &destination_fs, 0, "COPY-SOURCE",
                                &copied_directory));

    assert(fat32_list_root(&destination_fs, entries, 8u, &count));
    assert(find_named_entry(entries, count, "COPY-SOURCE",
                            &copied_directory));
    assert(fat32_list_directory(&destination_fs,
        copied_directory.first_cluster, entries, 8u, &count));
    assert(find_named_entry(entries, count, "NESTED", &copied_nested));
    assert(find_named_entry(entries, count, "ROOT.TXT", &file));
    uint8_t copied_data[sizeof(root_payload)];
    assert(fat32_read_file(&destination_fs, &file, 0u,
                           copied_data, sizeof(copied_data)));
    assert(memcmp(copied_data, root_payload, sizeof(root_payload)) == 0);

    fat32_dirent_t nested_entries[4], copied_file;
    assert(fat32_list_directory(&destination_fs, copied_nested.first_cluster,
                                nested_entries, 4u, &count));
    assert(find_named_entry(nested_entries, count, "HELLO.TXT", &copied_file));
    uint8_t nested_data[sizeof(nested_payload)];
    assert(fat32_read_file(&destination_fs, &copied_file, 0u,
                           nested_data, sizeof(nested_data)));
    assert(memcmp(nested_data, nested_payload, sizeof(nested_payload)) == 0);

    /* A read-only child blocks the move preflight without partial deletion. */
    fat32_dirent_t source_nested_entries[4], source_nested_file;
    assert(fat32_list_directory(&source_fs, nested_directory.first_cluster,
                                source_nested_entries, 4u, &count));
    assert(find_named_entry(source_nested_entries, count, "HELLO.TXT",
                            &source_nested_file));
    disk[source_nested_file.directory_sector]
        [source_nested_file.directory_offset + 11u] |= 0x01u;
    assert(!fat32_delete_directory_recursive(&source_fs, &source_directory));
    assert(fat32_list_directory(&source_fs, source_directory.first_cluster,
                                entries, 8u, &count));
    assert(count == 2u);
    disk[source_nested_file.directory_sector]
        [source_nested_file.directory_offset + 11u] &= (uint8_t)~0x01u;

    /* Move semantics recursively remove the source only after the copy exists. */
    assert(fat32_delete_directory_recursive(&source_fs, &source_directory));
    assert(fat32_list_root(&source_fs, entries, 8u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "APP.EDP") == 0);
}

static void test_large_text_file(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t file, entries[4];
    size_t count = 0u;
    for (size_t i = 0u; i < sizeof(large_text_payload); ++i)
        large_text_payload[i] = (i % 64u == 63u) ? (uint8_t)'\n' :
            (uint8_t)('A' + (i % 26u));
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file(&fs, 0, "LARGE.TXT", &file));
    assert(fat32_write_file(&fs, &file, large_text_payload,
                            sizeof(large_text_payload)));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(entries[1].size == sizeof(large_text_payload));
    assert(fat32_read_file(&fs, &entries[1], 0u, large_text_output,
                           sizeof(large_text_output)));
    assert(memcmp(large_text_output, large_text_payload,
                  sizeof(large_text_payload)) == 0);
}

static void test_delete_file(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t created, entries[4];
    size_t count = 0u;
    uint8_t payload[700];
    memset(payload, 0x6Cu, sizeof(payload));
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file(&fs, 0, "DELETE.ME", &created));
    assert(fat32_write_file(&fs, &created, payload, sizeof(payload)));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u && entries[1].size == sizeof(payload));
    uint32_t first_cluster = entries[1].first_cluster;
    assert(first_cluster >= 5u);
    assert(fat32_delete_file(&fs, &entries[1]));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    uint32_t released_fat_value =
        (uint32_t)disk[1][first_cluster * 4u] |
        ((uint32_t)disk[1][first_cluster * 4u + 1u] << 8) |
        ((uint32_t)disk[1][first_cluster * 4u + 2u] << 16) |
        ((uint32_t)disk[1][first_cluster * 4u + 3u] << 24);
    assert((released_fat_value & 0x0FFFFFFFu) == 0u);

    /* A read-only device or a directory handle cannot be deleted. */
    block_device_t read_only = *device;
    read_only.write = 0;
    read_only.flush = 0;
    fat32_fs_t ro_fs = {0};
    assert(fat32_mount(&ro_fs, &read_only));
    assert(!fat32_delete_file(&ro_fs, &entries[0]));
    fat32_dirent_t directory, nested_file;
    assert(fat32_create_directory(&fs, 0, "KEEP", &directory));
    assert(!fat32_delete_file(&fs, &directory));
    assert(fat32_create_file(&fs, &directory, "INSIDE.TXT", &nested_file));
    assert(!fat32_delete_empty_directory(&fs, &directory));

    fat32_dirent_t empty_directory;
    assert(fat32_create_directory(&fs, 0, "REMOVE", &empty_directory));
    uint32_t empty_cluster = empty_directory.first_cluster;
    assert(fat32_delete_empty_directory(&fs, &empty_directory));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    for (size_t i = 0; i < count; ++i)
        assert(strcmp(entries[i].name, "REMOVE") != 0);
    assert(fat_entry_value(empty_cluster) == 0u);

    assert(!fat32_delete_empty_directory(&ro_fs, &empty_directory));
}


static void test_delete_lfn_file(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t created, entries[4];
    size_t count = 0u;
    char name[FAT32_NAME_MAX + 1u];
    for (size_t i = 0u; i < FAT32_NAME_MAX; ++i)
        name[i] = (char)('A' + (i % 26u));
    name[FAT32_NAME_MAX] = 0;

    assert(fat32_mount(&fs, device));
    assert(fat32_create_file_lfn13(&fs, 0, name, &created));
    assert(created.parent_cluster == fs.root_cluster);
    assert(created.directory_sector == 5u);
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u && strcmp(entries[1].name, name) == 0);

    /* The LFN record spans the original root cluster and its extension. */
    assert(fat32_delete_file(&fs, &entries[1]));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    for (size_t slot = 1u; slot < 16u; ++slot)
        assert(disk[2][slot * 32u] == 0xE5u);
    for (size_t slot = 0u; slot < 6u; ++slot)
        assert(disk[5][slot * 32u] == 0xE5u);

    /* Deleted LFN slots are reusable for a new file with the same name. */
    assert(fat32_create_file_lfn13(&fs, 0, name, &created));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u && strcmp(entries[1].name, name) == 0);
}

static void test_rename_entry(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t original, second, old_directory, entries[64];
    size_t count = 0u;
    const uint8_t payload[] = "rename must preserve file data";
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file(&fs, 0, "OLD.TXT", &original));
    assert(fat32_write_file(&fs, &original, payload, sizeof(payload)));
    assert(fat32_list_root(&fs, entries, 64u, &count));
    assert(find_named_entry(entries, count, "OLD.TXT", &original));
    assert(fat32_create_file(&fs, 0, "OTHER.TXT", &second));
    assert(fat32_rename_entry(&fs, fs.root_cluster, &original, "NEW.TXT"));
    assert(fat32_create_directory(&fs, 0, "OLDDIR", &old_directory));
    assert(fat32_rename_entry(&fs, fs.root_cluster, &old_directory, "NEWDIR"));
    assert(fat32_list_root(&fs, entries, 64u, &count));
    fat32_dirent_t renamed, long_name;
    assert(find_named_entry(entries, count, "NEW.TXT", &renamed));
    assert(find_named_entry(entries, count, "NEWDIR", 0));
    assert(!find_named_entry(entries, count, "OLDDIR", 0));
    assert(!find_named_entry(entries, count, "OLD.TXT", 0));
    assert(fat32_rename_entry(&fs, fs.root_cluster, &renamed, "long-name.txt"));
    assert(fat32_list_root(&fs, entries, 64u, &count));
    assert(find_named_entry(entries, count, "long-name.txt", &renamed));
    uint8_t readback[sizeof(payload)];
    assert(fat32_read_file(&fs, &renamed, 0u, readback, sizeof(readback)));
    assert(memcmp(readback, payload, sizeof(payload)) == 0);
    assert(!fat32_rename_entry(&fs, fs.root_cluster, &renamed, "OTHER.TXT"));
    assert(!fat32_rename_entry(&fs, fs.root_cluster, &renamed, "../BAD.TXT"));
    assert(!fat32_rename_entry(&fs, fs.root_cluster, &renamed, "BAD."));

    block_device_t read_only = *device;
    read_only.write = 0;
    read_only.flush = 0;
    fat32_fs_t ro_fs = {0};
    assert(fat32_mount(&ro_fs, &read_only));
    assert(!fat32_rename_entry(&ro_fs, ro_fs.root_cluster, &renamed,
                               "READONLY.TXT"));

    /* Expand an existing LFN from two slots to the full 255-character name. */
    make_volume();
    fs = (fat32_fs_t){0};
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file_lfn13(&fs, 0, "limine.conf", &long_name));
    assert(fat32_rename_entry(&fs, fs.root_cluster, &long_name,
                              "EDITEK-BOOT.TXT"));
    assert(fat32_list_root(&fs, entries, 64u, &count));
    assert(find_named_entry(entries, count, "EDITEK-BOOT.TXT", &long_name));
    char maximum_name[FAT32_NAME_MAX + 1u];
    for (size_t i = 0u; i < 251u; ++i)
        maximum_name[i] = (char)('A' + (i % 26u));
    maximum_name[251] = '.';
    maximum_name[252] = 'T';
    maximum_name[253] = 'X';
    maximum_name[254] = 'T';
    maximum_name[255] = 0;
    assert(fat32_rename_entry(&fs, fs.root_cluster, &long_name, maximum_name));
    assert(fat32_list_root(&fs, entries, 64u, &count));
    assert(find_named_entry(entries, count, maximum_name, &long_name));
    assert(fat32_rename_entry(&fs, fs.root_cluster, &long_name, "EDITEK.txt"));
    assert(fat32_list_root(&fs, entries, 64u, &count));
    assert(find_named_entry(entries, count, "EDITEK.txt", &long_name));
    assert(!find_named_entry(entries, count, "limine.conf", 0));
    assert(fat32_rename_entry(&fs, fs.root_cluster, &long_name, "SHORT.TXT"));
    assert(fat32_list_root(&fs, entries, 64u, &count));
    assert(find_named_entry(entries, count, "SHORT.TXT", 0));
    assert(!find_named_entry(entries, count, "EDITEK.txt", 0));
}

static void test_full_directory_extension(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t created, entries[32];
    size_t count = 0u;
    assert(fat32_mount(&fs, device));
    for (size_t i = 1u; i < 16u; ++i) {
        uint8_t *entry = &disk[2][i * 32u];
        char name[11] = {
            'F', (char)('0' + (i / 10u)), (char)('0' + (i % 10u)),
            'A','A','A','A','A','T','X','T'
        };
        memcpy(entry, name, sizeof(name));
        entry[11] = 0x20u;
    }
    assert(fat32_create_file(&fs, 0, "NEWFILE.TXT", &created));
    assert(created.directory_sector == 5u && created.directory_offset == 0u);
    assert(fat32_list_root(&fs, entries, 32u, &count));
    assert(count == 17u);
    assert(strcmp(entries[16].name, "NEWFILE.TXT") == 0);
    assert(fat_entry_value(fs.root_cluster) == 5u);

    /* A one-slot tail is extended so the LFN and short entry stay adjacent. */
    make_volume();
    assert(fat32_mount(&fs, device));
    for (size_t i = 1u; i < 15u; ++i) {
        uint8_t *entry = &disk[2][i * 32u];
        char name[11] = {
            'G', (char)('0' + (i / 10u)), (char)('0' + (i % 10u)),
            'B','B','B','B','B','T','X','T'
        };
        memcpy(entry, name, sizeof(name));
        entry[11] = 0x20u;
    }
    assert(fat32_create_file_lfn13(&fs, 0, "limine.conf", &created));
    assert(created.directory_sector == 5u && created.directory_offset == 0u);
    assert(fat32_list_root(&fs, entries, 32u, &count));
    assert(count == 16u);
    assert(strcmp(entries[15].name, "limine.conf") == 0);
}

static void test_create_lfn_file(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t created, entries[4];
    size_t count = 0u;
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file_lfn13(&fs, 0, "limine.conf", &created));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "limine.conf") == 0);
    assert(entries[1].attributes == 0x20u);
    assert(entries[1].size == 0u);
    assert(disk[2][32u + 11u] == 0x0Fu);
    assert(disk[2][32u + 13u] == short_checksum(&disk[2][64u]));

    uint8_t payload[700], recovered[700];
    for (size_t i = 0; i < sizeof(payload); ++i)
        payload[i] = (uint8_t)(i ^ 0x5Au);
    assert(fat32_write_file(&fs, &entries[1], payload, sizeof(payload)));
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(strcmp(entries[1].name, "limine.conf") == 0);
    assert(fat32_read_file(&fs, &entries[1], 0u, recovered,
                           sizeof(recovered)));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);
    assert(!fat32_create_file_lfn13(&fs, 0, "limine.conf", &created));
    assert(fat32_create_file_lfn13(&fs, 0, "this-name-is-too-long", &created));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 3u);
    assert(strcmp(entries[2].name, "this-name-is-too-long") == 0);
}

static void test_create_long_lfn_file(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t created, entries[4];
    size_t count = 0u;
    char name[FAT32_NAME_MAX + 1u];
    assert(fat32_mount(&fs, device));

    /* A 14-character name needs two LFN slots plus its short alias. */
    assert(fat32_create_file_lfn13(&fs, 0, "EDITEK-BOOT.TXT", &created));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "EDITEK-BOOT.TXT") == 0);

    /* Spaces and punctuation remain in the LFN while the alias is sanitized. */
    make_volume();
    fs = (fat32_fs_t){0};
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file_lfn13(&fs, 0,
                                   "EDITEK OS Installer.txt", &created));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "EDITEK OS Installer.txt") == 0);

    /* A maximum-length name crosses the original directory cluster boundary. */
    for (size_t i = 0u; i < FAT32_NAME_MAX; ++i)
        name[i] = (char)('A' + (i % 26u));
    name[FAT32_NAME_MAX] = 0;
    make_volume();
    fs = (fat32_fs_t){0};
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file_lfn13(&fs, 0, name, &created));
    assert(fat_entry_value(fs.root_cluster) >= 5u);
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, name) == 0);
    assert(entries[1].directory_sector == 5u);
    assert(entries[1].directory_offset == 5u * 32u);

    /* Distinct long names with the same readable prefix receive distinct
       deterministic 8.3 aliases instead of being rejected as collisions. */
    assert(fat32_create_file_lfn13(&fs, 0,
        "ABCDEFANOTHERLONGNAME", &created));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 3u);
    assert(strcmp(entries[2].name, "ABCDEFANOTHERLONGNAME") == 0);
    assert(!fat32_create_file_lfn13(&fs, 0, "INVALID NAME. ", &created));

    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 3u && strcmp(entries[1].name, name) == 0);
    assert(strcmp(entries[2].name, "ABCDEFANOTHERLONGNAME") == 0);
}

static void test_create_long_directory(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t directory, entries[8], children[4];
    size_t count = 0u;
    assert(fat32_mount(&fs, device));
    assert(fat32_create_directory(&fs, 0, "EDITEK DATA FILES", &directory));
    assert(directory.attributes == 0x10u);
    assert(directory.parent_cluster == fs.root_cluster);
    assert(fat32_list_root(&fs, entries, 8u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "EDITEK DATA FILES") == 0);
    assert(fat32_list_directory(&fs, directory.first_cluster,
                                children, 4u, &count));
    assert(count == 0u);

    uint32_t directory_cluster = directory.first_cluster;
    assert(fat32_delete_empty_directory(&fs, &directory));
    assert(fat_entry_value(directory_cluster) == 0u);
    assert(fat32_list_root(&fs, entries, 8u, &count));
    assert(count == 1u);
    assert(!find_named_entry(entries, count, "EDITEK DATA FILES", 0));

    /* The LFN slots are reclaimed and the same long folder can be recreated. */
    assert(fat32_create_directory(&fs, 0, "EDITEK DATA FILES", &directory));
    assert(fat32_list_root(&fs, entries, 8u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "EDITEK DATA FILES") == 0);
}

static void test_create_directories(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t root_entries[4], efi, efi_entries[4], boot, boot_entries[4];
    fat32_dirent_t file;
    size_t count = 0u;
    assert(fat32_mount(&fs, device));
    assert(fat32_create_directory(&fs, 0, "EFI", &efi));
    assert(efi.attributes == 0x10u && efi.first_cluster >= 5u);
    assert(fat32_list_root(&fs, root_entries, 4u, &count));
    assert(count == 2u && (root_entries[1].attributes & 0x10u));
    assert(fat32_list_directory(&fs, efi.first_cluster, efi_entries,
                                4u, &count));
    assert(count == 0u);
    uint8_t *dot = &disk[efi.first_cluster][0];
    assert(dot[0] == '.' && dot[11] == 0x10u);
    uint8_t *dotdot = dot + 32u;
    assert(dotdot[0] == '.' && dotdot[1] == '.' && dotdot[11] == 0x10u);
    assert((uint32_t)dotdot[26] + ((uint32_t)dotdot[27] << 8) +
           ((uint32_t)dotdot[20] << 16) + ((uint32_t)dotdot[21] << 24) ==
           fs.root_cluster);

    assert(fat32_create_directory(&fs, &root_entries[1], "BOOT", &boot));
    assert(boot.attributes == 0x10u);
    assert(fat32_list_directory(&fs, boot.first_cluster, boot_entries,
                                4u, &count));
    assert(count == 0u);
    assert(fat32_create_file(&fs, &boot, "BOOTX64.EFI", &file));
    assert(file.directory_sector ==
           (uint64_t)(2u + (boot.first_cluster - 2u)));

    /* A failed directory-cluster allocation must not leave a visible file. */
    make_volume();
    assert(fat32_mount(&fs, device));
    fail_write_lba = 5u;
    assert(!fat32_create_directory(&fs, 0, "FAILDIR", &efi));
    fail_write_lba = UINT64_MAX;
    assert(fat32_list_root(&fs, root_entries, 4u, &count));
    assert(count == 1u);
    assert(disk[1][5u * 4u] == 0u);
}

static void test_create_and_extend_file(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    fat32_dirent_t created, entries[4];
    size_t count = 0u;
    uint8_t payload[1200], recovered[1200];
    for (size_t i = 0; i < sizeof(payload); ++i)
        payload[i] = (uint8_t)((i * 13u + 7u) & 0xFFu);
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file(&fs, 0, "BOOTX64.EFI", &created));
    assert(created.first_cluster == 0u && created.size == 0u);
    assert(fat32_write_file(&fs, &created, payload, sizeof(payload)));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 2u);
    assert(strcmp(entries[1].name, "BOOTX64.EFI") == 0);
    assert(entries[1].size == sizeof(payload));
    assert(entries[1].first_cluster >= 5u);
    assert(fat32_read_file(&fs, &entries[1], 0u, recovered,
                           sizeof(recovered)));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);

    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(entries[1].size == sizeof(payload));
    assert(fat32_read_file(&fs, &entries[1], 0u, recovered,
                           sizeof(recovered)));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);


    /* Extending an existing chain preserves its old prefix and persists the link. */
    make_volume();
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u && entries[0].size == 700u);
    assert(fat32_write_file(&fs, &entries[0], payload, sizeof(payload)));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(entries[0].size == sizeof(payload));
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);
    fs.mounted = 0;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(entries[0].size == sizeof(payload));
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);

    /* Allocation/data/metadata failures leave a newly-created file empty. */
    make_volume();
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file(&fs, 0, "FAILED.EFI", &created));
    fail_write_lba = 6u;
    assert(!fat32_write_file(&fs, &created, payload, sizeof(payload)));
    fail_write_lba = UINT64_MAX;
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(entries[1].size == 0u && entries[1].first_cluster == 0u);
    assert(disk[1][5u * 4u] == 0u);

    make_volume();
    assert(fat32_mount(&fs, device));
    assert(fat32_create_file(&fs, 0, "METAFAIL.EFI", &created));
    fail_write_lba = 2u;
    assert(!fat32_write_file(&fs, &created, payload, sizeof(payload)));
    fail_write_lba = UINT64_MAX;
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(entries[1].size == 0u && entries[1].first_cluster == 0u);
    assert(disk[1][5u * 4u] == 0u);
}

static void test_create_file_in_subdirectory(block_device_t *device) {
    make_volume();
    uint8_t *directory_entry = &disk[2][32u];
    memcpy(directory_entry, "SUBDIR     ", 11u);
    directory_entry[11] = 0x10u;
    put16(directory_entry + 20u, 0u);
    put16(directory_entry + 26u, 5u);
    put32(directory_entry + 28u, 0u);
    fat_entry(5u, 0x0FFFFFFFu);

    fat32_fs_t fs = {0};
    fat32_dirent_t root_entries[4], created, child_entries[4];
    size_t count = 0u;
    assert(fat32_mount(&fs, device));
    assert(fat32_list_root(&fs, root_entries, 4u, &count));
    assert(count == 2u);
    assert(root_entries[1].attributes & 0x10u);
    assert(fat32_create_file(&fs, &root_entries[1], "BOOTX64.EFI",
                             &created));
    assert(created.directory_sector == 5u);
    assert(fat32_list_directory(&fs, 5u, child_entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(child_entries[0].name, "BOOTX64.EFI") == 0);

    /* A directory entry cannot authorize writes into an unallocated cluster. */
    make_volume();
    assert(fat32_mount(&fs, device));
    uint8_t root_before[BLOCKDEV_SECTOR_SIZE];
    memcpy(root_before, disk[2], sizeof(root_before));
    fat_entry(2u, 0u);
    assert(!fat32_create_file(&fs, 0, "NOCLUSTER.TXT", &created));
    assert(memcmp(root_before, disk[2], sizeof(root_before)) == 0);
}

static void test_cluster_allocation(block_device_t *device) {
    make_volume();
    fat32_fs_t fs = {0};
    assert(fat32_mount(&fs, device));
    assert(fs.fat_mirroring_enabled == 1);
    uint32_t allocated = 0u;
    assert(fat32_allocate_cluster(&fs, &allocated));
    assert(allocated == 5u);
    assert(disk[1][allocated * 4u] == 0xFFu);
    assert(disk[1][allocated * 4u + 1u] == 0xFFu);
    assert(disk[1][allocated * 4u + 2u] == 0xFFu);
    assert(disk[1][allocated * 4u + 3u] == 0x0Fu);
    for (size_t i = 0; i < BLOCKDEV_SECTOR_SIZE; ++i)
        assert(disk[5][i] == 0u);
    uint32_t second = 0u;
    assert(fat32_allocate_cluster(&fs, &second));
    assert(second == 6u);
    assert(second != allocated);
}

static void test_mirrored_fat_allocation(block_device_t *device) {
    make_volume();
    uint8_t root[BLOCKDEV_SECTOR_SIZE];
    uint8_t file_first[BLOCKDEV_SECTOR_SIZE];
    uint8_t file_second[BLOCKDEV_SECTOR_SIZE];
    uint8_t fat[BLOCKDEV_SECTOR_SIZE];
    memcpy(root, disk[2], sizeof(root));
    memcpy(file_first, disk[3], sizeof(file_first));
    memcpy(file_second, disk[4], sizeof(file_second));
    memcpy(fat, disk[1], sizeof(fat));
    memcpy(disk[2], fat, sizeof(fat));
    memcpy(disk[3], root, sizeof(root));
    memcpy(disk[4], file_first, sizeof(file_first));
    memcpy(disk[5], file_second, sizeof(file_second));
    disk[0][16] = 2u;

    fat32_fs_t fs = {0};
    assert(fat32_mount(&fs, device));
    assert(fs.fat_mirroring_enabled == 1);
    uint32_t allocated = 0xDEADBEEFu;
    /* Fail the second FAT copy: the first copy must be rolled back. */
    fail_write_lba = 2u;
    assert(!fat32_allocate_cluster(&fs, &allocated));
    assert(allocated == 0xDEADBEEFu);
    assert(disk[1][5u * 4u] == 0u);
    assert(disk[2][5u * 4u] == 0u);
    fail_write_lba = UINT64_MAX;

    assert(fat32_allocate_cluster(&fs, &allocated));
    assert(allocated == 5u);
    for (uint32_t copy = 0; copy < 2u; ++copy) {
        size_t offset = (size_t)allocated * 4u;
        assert(disk[1u + copy][offset] == 0xFFu);
        assert(disk[1u + copy][offset + 1u] == 0xFFu);
        assert(disk[1u + copy][offset + 2u] == 0xFFu);
        assert(disk[1u + copy][offset + 3u] == 0x0Fu);
    }
    for (size_t i = 0; i < BLOCKDEV_SECTOR_SIZE; ++i)
        assert(disk[6][i] == 0u);
}

static void test_active_fat_cluster_allocation(block_device_t *device) {
    make_volume();
    uint8_t root[BLOCKDEV_SECTOR_SIZE];
    uint8_t first_data[BLOCKDEV_SECTOR_SIZE];
    uint8_t second_data[BLOCKDEV_SECTOR_SIZE];
    memcpy(root, disk[2], sizeof(root));
    memcpy(first_data, disk[3], sizeof(first_data));
    memcpy(second_data, disk[4], sizeof(second_data));
    memcpy(disk[3], root, sizeof(root));
    memcpy(disk[4], first_data, sizeof(first_data));
    memcpy(disk[5], second_data, sizeof(second_data));
    memset(disk[1], 0, BLOCKDEV_SECTOR_SIZE);
    memset(disk[2], 0, BLOCKDEV_SECTOR_SIZE);
    disk[0][16] = 2u;
    put16(disk[0] + 40, 0x0081u); /* Mirroring off; FAT 1 active. */

    for (uint32_t copy = 0; copy < 2u; ++copy) {
        fat_entry_copy(copy, 2u, 0x0FFFFFFFu);
        fat_entry_copy(copy, 3u, 4u);
        fat_entry_copy(copy, 4u, 0x0FFFFFFFu);
    }
    /* FAT 0 marks cluster 5 occupied; active FAT 1 leaves it free. */
    fat_entry_copy(0u, 5u, 0x0FFFFFF7u);

    fat32_fs_t fs = {0};
    assert(fat32_mount(&fs, device));
    assert(fs.active_fat == 1u);
    assert(fs.fat_mirroring_enabled == 0);
    uint32_t allocated = 0u;
    assert(fat32_allocate_cluster(&fs, &allocated));
    assert(allocated == 5u);

    size_t offset = 5u * 4u;
    /* Inactive FAT 0 retains its bad-cluster marker. */
    assert(disk[1][offset] == 0xF7u);
    assert(disk[1][offset + 1u] == 0xFFu);
    assert(disk[1][offset + 2u] == 0xFFu);
    assert(disk[1][offset + 3u] == 0x0Fu);
    /* Active FAT 1 receives the new end-of-chain marker. */
    assert(disk[2][offset] == 0xFFu);
    assert(disk[2][offset + 1u] == 0xFFu);
    assert(disk[2][offset + 2u] == 0xFFu);
    assert(disk[2][offset + 3u] == 0x0Fu);
}

static void test_root_cluster_bpb_bounds(block_device_t *device) {
    fat32_fs_t fs = {0};
    make_volume();
    put32(disk[0] + 44u, 1u);
    assert(!fat32_mount(&fs, device));
    assert(!fs.mounted);

    make_volume();
    put32(disk[0] + 44u, 128u);
    assert(!fat32_mount(&fs, device));
    assert(!fs.mounted);
}

static void test_root_cluster_allocation_validation(block_device_t *device) {
    static const uint32_t invalid_entries[] = {
        0u, 1u, 0x0FFFFFF0u, 0x0FFFFFF7u, 128u
    };
    fat32_fs_t fs = {0};
    for (size_t i = 0; i < sizeof(invalid_entries) / sizeof(invalid_entries[0]);
         ++i) {
        make_volume();
        fat_entry(2u, invalid_entries[i]);
        assert(!fat32_mount(&fs, device));
        assert(!fs.mounted);
    }
}

static void test_cluster_allocation_exhaustion(block_device_t *device) {
    make_volume();
    for (uint32_t cluster = 5u; cluster <= 127u; ++cluster)
        fat_entry(cluster, 0x0FFFFFFFu);
    fat32_fs_t fs = {0};
    assert(fat32_mount(&fs, device));
    uint32_t untouched = 0xDEADBEEFu;
    assert(!fat32_allocate_cluster(&fs, &untouched));
    assert(untouched == 0xDEADBEEFu);
}

#define HIGH_LBA_PARTITION_START ((1ULL << 32) + 100u)
#define HIGH_LBA_DISK_SECTORS ((1ULL << 33) + 4096u)
static uint8_t high_lba_volume[TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];

static int high_lba_read(block_device_t *device, uint64_t lba,
                         uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba < HIGH_LBA_PARTITION_START ||
        lba - HIGH_LBA_PARTITION_START >= TEST_SECTORS ||
        count > TEST_SECTORS - (lba - HIGH_LBA_PARTITION_START))
        return 0;
    memcpy(buffer, &high_lba_volume[lba - HIGH_LBA_PARTITION_START][0],
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}

static void test_fat32_mount_above_32bit_lba(void) {
    make_volume();
    memcpy(high_lba_volume, disk, sizeof(high_lba_volume));

    block_device_t large_parent = {
        "large-lba-parent", HIGH_LBA_DISK_SECTORS,
        high_lba_read, 0, 0, 0
    };
    partition_blockdev_t view = {0};
    fat32_fs_t fs = {0};
    fat32_dirent_t entries[2];
    size_t count = 0u;
    uint8_t recovered[700];

    assert(partition_view_init_read_only(&view, &large_parent,
                                         HIGH_LBA_PARTITION_START,
                                         TEST_SECTORS));
    assert(fat32_mount(&fs, &view.device));
    assert(fat32_list_root(&fs, entries, 2u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "APP.EDP") == 0);
    assert(fat32_read_file(&fs, &entries[0], 0u, recovered,
                           sizeof(recovered)));
    for (size_t i = 0; i < sizeof(recovered); ++i)
        assert(recovered[i] == (uint8_t)((i * 3u) & 0xFFu));
}

int main(void) {
    block_device_t device = {
        "fat32-test", TEST_DISK_SECTORS, disk_read, disk_write, disk_flush, 0
    };
    make_volume();
    fat32_fs_t fs = {0};
    assert(fat32_mount(&fs, &device));

    fat32_dirent_t entries[4];
    size_t count = 0;
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "APP.EDP") == 0);
    assert(entries[0].size == 700u);
    assert(entries[0].first_cluster == 3u);

    /* Paged listing returns consecutive slices and detects a next page. */
    fat32_dirent_t page_entries[1];
    size_t page_count = 0;
    int has_more = 0;
    uint8_t *second = &disk[2][32u];
    memset(second, 0, 32u);
    memcpy(second, "SECOND  TXT", 11u);
    second[11] = 0x20u;
    assert(fat32_list_directory_page(&fs, fs.root_cluster, 0u,
                                     page_entries, 1u, &page_count,
                                     &has_more));
    assert(page_count == 1u && has_more);
    assert(strcmp(page_entries[0].name, "APP.EDP") == 0);
    assert(fat32_list_directory_page(&fs, fs.root_cluster, 1u,
                                     page_entries, 1u, &page_count,
                                     &has_more));
    assert(page_count == 1u && !has_more);
    assert(strcmp(page_entries[0].name, "SECOND.TXT") == 0);
    memset(second, 0, 32u);

    uint8_t recovered[700];
    assert(fat32_read_file(&fs, &entries[0], 0, recovered,
                           sizeof(recovered)));
    for (unsigned i = 0; i < sizeof(recovered); ++i)
        assert(recovered[i] == (uint8_t)((i * 3u) & 0xFFu));

    /* Exercise the same FAT32-read -> EDITEKFS-write path used by File Manager. */
    block_device_t editek_device = {
        "editekfs-test", EDITEK_TEST_SECTORS, editek_disk_read,
        editek_disk_write, editek_disk_flush, 0
    };
    memset(editek_disk, 0, sizeof(editek_disk));
    assert(editekfs_format(&editek_device));
    editekfs_node_t root = {0};
    root.type = VFS_DIRECTORY;
    root.parent = -1;
    strcpy(root.name, "EDITEK");
    assert(editekfs_write_node(0u, &root));
    vfs_init();
    assert(vfs_attach_storage(&editek_device));
    int imported = vfs_create_file_data(0, "APP.EDP", recovered,
                                        sizeof(recovered));
    assert(imported >= 0);
    assert(vfs_create_file_data(0, "APP.EDP", recovered,
                                sizeof(recovered)) == -1);
    vfs_init();
    assert(vfs_attach_storage(&editek_device));
    imported = vfs_find_path("/APP.EDP");
    assert(imported >= 0);
    uint8_t imported_bytes[700];
    size_t imported_count = 0;
    assert(vfs_read_file_data(imported, 0u, imported_bytes,
                              sizeof(imported_bytes), &imported_count));
    assert(imported_count == sizeof(recovered));
    assert(memcmp(imported_bytes, recovered, sizeof(recovered)) == 0);

    uint8_t unaligned[701];
    assert(fat32_read_file(&fs, &entries[0], 0u, unaligned + 1u, 700u));
    for (size_t i = 0; i < 700u; ++i)
        assert(unaligned[i + 1u] == (uint8_t)((i * 3u) & 0xFFu));

    uint8_t partial[200];
    assert(fat32_read_file(&fs, &entries[0], 500u, partial,
                           sizeof(partial)));
    for (unsigned i = 0; i < sizeof(partial); ++i)
        assert(partial[i] == (uint8_t)(((i + 500u) * 3u) & 0xFFu));
    assert(fat32_read_file(&fs, &entries[0], 700u, partial, 0u));
    assert(!fat32_read_file(&fs, &entries[0], 701u, partial, 0u));

    /* Cyclic and prematurely terminated cluster chains are rejected. */
    fat_entry(3u, 3u);
    assert(!fat32_read_file(&fs, &entries[0], 0, recovered,
                            sizeof(recovered)));
    fat_entry(3u, 0x0FFFFFFFu);
    assert(!fat32_read_file(&fs, &entries[0], 0, recovered,
                            sizeof(recovered)));

    /* Root directory cycles are rejected when the cluster has no end marker. */
    for (size_t offset = 32u; offset < BLOCKDEV_SECTOR_SIZE; offset += 32u)
        disk[2][offset] = 0xE5u;
    fat_entry(2u, 2u);
    assert(!fat32_list_root(&fs, entries, 4u, &count));

    test_lfn_names(&device);
    test_maximum_lfn_name_across_clusters(&device);
    test_active_fat_selection(&device);
    test_nested_directory_listing(&device);
    test_multi_cluster_directory_cycle(&device);
    test_partition_offset_mount();
    test_fat32_mount_above_32bit_lba();
    test_read_only_mount(&device);
    test_in_place_file_write(&device);
    test_empty_file_cluster_validation(&device);
    test_create_file(&device);
    test_create_and_extend_file(&device);
    test_create_file_in_subdirectory(&device);
    test_create_long_directory(&device);
    test_create_directories(&device);
    test_cross_volume_file_copy(&device);
    test_recursive_directory_copy_and_move(&device);
    test_large_text_file(&device);
    test_delete_file(&device);
    test_delete_lfn_file(&device);
    test_rename_entry(&device);
    test_fat32_free_cluster_count(&device);
    test_uefi_installer(&device);
    test_full_directory_extension(&device);
    test_create_lfn_file(&device);
    test_create_long_lfn_file(&device);
    test_cluster_allocation(&device);
    test_mirrored_fat_allocation(&device);
    test_active_fat_cluster_allocation(&device);
    test_root_cluster_bpb_bounds(&device);
    test_root_cluster_allocation_validation(&device);
    test_cluster_allocation_exhaustion(&device);

    /* A BPB volume larger than its backing device must not mount. */
    make_volume();
    block_device_t short_device = device;
    short_device.sector_count = TEST_SECTORS - 1u;
    assert(!fat32_mount(&fs, &short_device));

    /* Unsupported FAT32 filesystem versions must not mount. */
    make_volume();
    put16(disk[0] + 42u, 1u);
    assert(!fat32_mount(&fs, &device));

    /* FAT32 uses the 32-bit total-sector BPB field, not TotSec16. */
    make_volume();
    put16(disk[0] + 19u, 1u);
    assert(!fat32_mount(&fs, &device));

    /* Reserved extended-flags bits are rejected. */
    make_volume();
    put16(disk[0] + 40u, 0x0010u);
    assert(!fat32_mount(&fs, &device));
    make_volume();
    put16(disk[0] + 40u, 0x0100u);
    assert(!fat32_mount(&fs, &device));

    /* FAT must have enough entries for every data cluster. */
    make_volume();
    put32(disk[0] + 32u, TEST_DISK_SECTORS);
    assert(!fat32_mount(&fs, &device));

    /* Invalid sector geometry must not mount. */
    make_volume();
    put16(disk[0] + 11, 1024u);
    assert(!fat32_mount(&fs, &device));

    puts("EDITEK FAT32 READ/WRITE TEST: PASS");
    return 0;
}
