#include "fat32.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_SECTORS 128u
static uint8_t disk[TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];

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
    if (!buffer || !count || lba >= TEST_SECTORS ||
        count > TEST_SECTORS - lba) return 0;
    memcpy(buffer, &disk[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int disk_write(block_device_t *device, uint64_t lba,
                      uint32_t count, const void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= TEST_SECTORS ||
        count > TEST_SECTORS - lba) return 0;
    memcpy(&disk[lba][0], buffer, (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int disk_flush(block_device_t *device) { (void)device; return 1; }

static void fat_entry(uint32_t cluster, uint32_t value) {
    put32(&disk[1][cluster * 4u], value);
}
static void make_volume(void);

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

static void make_nested_lfn_volume(void) {
    static const char long_name[] = "NOTEPAD INSTALLER.EDP";
    static const uint8_t short_name[11] = {
        'N','O','T','E','P','A','~','1','E','D','P'
    };
    make_volume();
    fat_entry(5u, 0x0FFFFFFFu);
    uint8_t *root = disk[2];
    memset(root, 0, BLOCKDEV_SECTOR_SIZE);
    memcpy(root, "APPS       ", 11u);
    root[11] = 0x10u;
    put16(root + 20u, 0u);
    put16(root + 26u, 5u);

    uint8_t *directory = disk[5];
    memset(directory, 0, BLOCKDEV_SECTOR_SIZE);
    uint8_t checksum = short_checksum(short_name);
    set_lfn_entry(directory, 2u, 1, long_name,
                  sizeof(long_name) - 1u, checksum);
    set_lfn_entry(directory + 32u, 1u, 0, long_name,
                  sizeof(long_name) - 1u, checksum);
    uint8_t *file = directory + 64u;
    memcpy(file, short_name, sizeof(short_name));
    file[11] = 0x20u;
    put16(file + 20u, 0u);
    put16(file + 26u, 3u);
    put32(file + 28u, 700u);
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

int main(void) {
    block_device_t device = {
        "fat32-test", TEST_SECTORS, disk_read, disk_write, disk_flush, 0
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

    uint8_t recovered[700];
    assert(fat32_read_file(&fs, &entries[0], 0, recovered,
                           sizeof(recovered)));
    for (unsigned i = 0; i < sizeof(recovered); ++i)
        assert(recovered[i] == (uint8_t)((i * 3u) & 0xFFu));

    uint8_t partial[200];
    assert(fat32_read_file(&fs, &entries[0], 500u, partial,
                           sizeof(partial)));
    for (unsigned i = 0; i < sizeof(partial); ++i)
        assert(partial[i] == (uint8_t)(((i + 500u) * 3u) & 0xFFu));
    assert(fat32_read_file(&fs, &entries[0], 700u, partial, 0u));
    assert(!fat32_read_file(&fs, &entries[0], 701u, partial, 0u));

    /* A valid multi-entry LFN replaces its 8.3 alias for package discovery. */
    make_lfn_volume();
    assert(fat32_mount(&fs, &device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "EDITEK INSTALLER.EDP") == 0);
    assert(entries[0].size == 700u);
    assert(fat32_read_file(&fs, &entries[0], 0, recovered,
                           sizeof(recovered)));

    /* A checksum mismatch safely falls back to the short alias. */
    disk[2][13] ^= 0x01u;
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "EDITEK~1.EDP") == 0);

    /* Unsupported UTF-16 names are not mis-decoded as ASCII. */
    make_lfn_volume();
    put16(disk[2] + 1u, 0x03A9u);
    assert(fat32_mount(&fs, &device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "EDITEK~1.EDP") == 0);

    /* Directory-cluster listing exposes long filenames below the root. */
    make_nested_lfn_volume();
    assert(fat32_mount(&fs, &device));
    assert(fat32_list_root(&fs, entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "APPS") == 0);
    assert((entries[0].attributes & 0x10u) != 0u);
    assert(fat32_list_directory(&fs, entries[0].first_cluster,
                                entries, 4u, &count));
    assert(count == 1u);
    assert(strcmp(entries[0].name, "NOTEPAD INSTALLER.EDP") == 0);
    assert(fat32_read_file(&fs, &entries[0], 0, recovered,
                           sizeof(recovered)));
    assert(!fat32_list_directory(&fs, 0u, entries, 4u, &count));
    assert(!fat32_list_directory(&fs, fs.max_cluster + 1u,
                                 entries, 4u, &count));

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

    /* Invalid sector geometry must not mount. */
    make_volume();
    put16(disk[0] + 11, 1024u);
    assert(!fat32_mount(&fs, &device));

    puts("EDITEK FAT32 READ-ONLY TEST: PASS");
    return 0;
}
