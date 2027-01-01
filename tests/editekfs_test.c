#include "editekfs.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

#define MOCK_SECTORS 128u

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t type;
    int16_t parent;
    char name[EDITEKFS_NAME_MAX + 1u];
    uint64_t file_size;
    uint64_t data_lba;
    uint32_t data_sectors;
    uint8_t content[EDITEKFS_CONTENT_MAX];
    uint32_t checksum;
    uint32_t data_checksum;
    uint32_t data_checksum_magic;
    uint8_t reserved[512u - 4u - 1u - 2u -
                     (EDITEKFS_NAME_MAX + 1u) - 8u - 8u - 4u -
                     EDITEKFS_CONTENT_MAX - 12u];
} test_node_sector_t;

_Static_assert(sizeof(test_node_sector_t) == 512u, "test node sector size");

static uint32_t test_hash_bytes(uint32_t hash,
                                  const uint8_t *bytes, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}

static uint32_t test_node_checksum(const test_node_sector_t *node) {
    const uint8_t *bytes = (const uint8_t *)node;
    uint32_t hash = test_hash_bytes(2166136261u, bytes,
                                    offsetof(test_node_sector_t, checksum));
    if (node->data_checksum_magic == EDITEKFS_DATA_CHECKSUM_MAGIC) {
        hash = test_hash_bytes(hash, (const uint8_t *)&node->data_checksum,
                               sizeof(node->data_checksum));
        hash = test_hash_bytes(hash,
                               (const uint8_t *)&node->data_checksum_magic,
                               sizeof(node->data_checksum_magic));
    }
    return hash;
}

typedef struct __attribute__((packed)) {
    uint8_t magic[8];
    uint32_t version;
    uint32_t node_count;
    uint64_t device_sectors;
    uint8_t reserved[488];
} test_v1_super_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t type;
    int16_t parent;
    char name[EDITEKFS_NAME_MAX + 1u];
    char content[EDITEKFS_CONTENT_MAX];
    uint32_t checksum;
    uint8_t reserved[512u - 4u - 1u - 2u -
                     (EDITEKFS_NAME_MAX + 1u) -
                     EDITEKFS_CONTENT_MAX - 4u];
} test_v1_node_sector_t;

_Static_assert(sizeof(test_v1_super_t) == 512u, "v1 superblock size");
_Static_assert(sizeof(test_v1_node_sector_t) == 512u, "v1 node size");

static uint8_t migration_source_disk[MOCK_SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint8_t migration_destination_disk[MOCK_SECTORS][BLOCKDEV_SECTOR_SIZE];

static uint32_t test_v1_checksum(const test_v1_node_sector_t *node) {
    return test_hash_bytes(2166136261u, (const uint8_t *)node,
                           offsetof(test_v1_node_sector_t, checksum));
}

static void test_make_v1_volume(
    uint8_t storage[MOCK_SECTORS][BLOCKDEV_SECTOR_SIZE]) {
    memset(storage, 0, MOCK_SECTORS * BLOCKDEV_SECTOR_SIZE);
    test_v1_super_t super = {0};
    memcpy(super.magic, "EDITEKFS", 8);
    super.version = 1;
    super.node_count = EDITEKFS_MAX_NODES;
    super.device_sectors = MOCK_SECTORS;
    memcpy(storage[1], &super, sizeof(super));

    test_v1_node_sector_t node = {0};
    node.magic = 0x45444E31u;
    node.type = 1;
    node.parent = -1;
    memcpy(node.name, "EDITEK", sizeof("EDITEK"));
    node.checksum = test_v1_checksum(&node);
    memcpy(storage[2], &node, sizeof(node));

    memset(&node, 0, sizeof(node));
    node.magic = 0x45444E31u;
    node.type = 1;
    node.parent = 0;
    memcpy(node.name, "DOCUMENTS", sizeof("DOCUMENTS"));
    node.checksum = test_v1_checksum(&node);
    memcpy(storage[3], &node, sizeof(node));

    memset(&node, 0, sizeof(node));
    node.magic = 0x45444E31u;
    node.type = 2;
    node.parent = 1;
    memcpy(node.name, "WELCOME.TXT", sizeof("WELCOME.TXT"));
    memcpy(node.content, "LEGACY EDITEK DATA", sizeof("LEGACY EDITEK DATA"));
    node.checksum = test_v1_checksum(&node);
    memcpy(storage[4], &node, sizeof(node));
}

static uint8_t disk[MOCK_SECTORS][BLOCKDEV_SECTOR_SIZE];
static int writes_before_failure = -1;
static int reads_before_failure = -1;
static int flushes_before_failure = -1;
static int fail_write_once_after = -1;

static int mock_read(block_device_t *device, uint64_t lba,
                     uint32_t count, void *buffer) {
    uint8_t (*storage)[BLOCKDEV_SECTOR_SIZE] = device->context
        ? (uint8_t (*)[BLOCKDEV_SECTOR_SIZE])device->context : disk;
    if (lba > MOCK_SECTORS || count > MOCK_SECTORS - lba) return 0;
    if (reads_before_failure == 0) return 0;
    if (reads_before_failure > 0) --reads_before_failure;
    memcpy(buffer, &storage[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}

static int mock_write(block_device_t *device, uint64_t lba,
                      uint32_t count, const void *buffer) {
    uint8_t (*storage)[BLOCKDEV_SECTOR_SIZE] = device->context
        ? (uint8_t (*)[BLOCKDEV_SECTOR_SIZE])device->context : disk;
    if (lba > MOCK_SECTORS || count > MOCK_SECTORS - lba) return 0;
    if (writes_before_failure == 0) return 0;
    if (writes_before_failure > 0) --writes_before_failure;
    if (fail_write_once_after == 0) {
        fail_write_once_after = -1;
        return 0;
    }
    if (fail_write_once_after > 0) --fail_write_once_after;
    memcpy(&storage[lba][0], buffer, (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}

static int mock_flush(block_device_t *device) {
    (void)device;
    if (flushes_before_failure == 0) return 0;
    if (flushes_before_failure > 0) --flushes_before_failure;
    return 1;
}

static void test_install_failure_invalidates_superblock(block_device_t *device) {
    memset(disk, 0xA5, sizeof(disk));
    fail_write_once_after = 67; /* Fail while populating the starter tree. */
    assert(!editekfs_install(device));
    fail_write_once_after = -1;
    for (size_t i = 0; i < BLOCKDEV_SECTOR_SIZE; ++i)
        assert(disk[1][i] == 0u);
    assert(!editekfs_mount(device));
    memset(disk, 0, sizeof(disk));
}

static void test_inline_nodes_and_mount(block_device_t *device) {
    editekfs_node_t in = {0};
    editekfs_node_t out;
    in.type = 2;
    in.parent = 0;
    memcpy(in.name, "HELLO.TXT", sizeof("HELLO.TXT"));
    memcpy(in.content, "EDITEK DISK DATA", sizeof("EDITEK DISK DATA"));
    assert(!editekfs_mount(device));
    assert(editekfs_format(device));
    assert(editekfs_is_v2(device));
    block_device_t read_only = *device;
    read_only.write = 0;
    read_only.flush = 0;
    assert(editekfs_is_v2(&read_only));
    assert(editekfs_is_mounted());
    editekfs_node_t root = {0};
    root.type = 1;
    root.parent = -1;
    memcpy(root.name, "EDITEK", sizeof("EDITEK"));
    assert(editekfs_write_node(0, &root));
    assert(editekfs_write_node(3, &in));
    assert(editekfs_read_node(3, &out));
    assert(out.type == 2 && out.parent == 0);
    assert(strcmp(out.name, "HELLO.TXT") == 0);
    assert(strcmp(out.content, "EDITEK DISK DATA") == 0);
    assert(out.file_size == strlen("EDITEK DISK DATA"));

    /* Simulate reboot: the on-disk version-2 metadata must mount again. */
    assert(editekfs_mount(device));
    memset(&out, 0, sizeof(out));
    assert(editekfs_read_node(3, &out));
    assert(strcmp(out.content, "EDITEK DISK DATA") == 0);

    disk[2u + 3u][10] ^= 0x01u;
    assert(!editekfs_read_node(3, &out));
    disk[2u + 3u][10] ^= 0x01u;
}

static void test_install_tree(block_device_t *device) {
    editekfs_node_t out;
    memset(disk, 0, sizeof(disk));
    assert(!editekfs_mount(device));
    assert(editekfs_install(device));
    assert(editekfs_is_v2(device));
    assert(editekfs_read_node(0, &out));
    assert(out.type == 1 && out.parent == -1);
    assert(strcmp(out.name, "EDITEK") == 0);
    assert(editekfs_read_node(2, &out));
    assert(out.type == 2 && out.parent == 1);
    assert(strcmp(out.name, "WELCOME.TXT") == 0);
    assert(strcmp(out.content, "WELCOME TO EDITEK OS.") == 0);
    assert(out.file_size == strlen("WELCOME TO EDITEK OS."));
    assert(editekfs_mount(device));
    assert(editekfs_read_node(6, &out));
    assert(strcmp(out.name, "SAMPLE.TXT") == 0);
}

static void test_binary_multisector_roundtrip(block_device_t *device) {
    static uint8_t payload[1500];
    static uint8_t output[1600];
    editekfs_node_t node;
    for (size_t i = 0; i < sizeof(payload); ++i)
        payload[i] = (uint8_t)((i * 73u) ^ (i >> 2));

    memset(&node, 0, sizeof(node));
    node.type = 2;
    node.parent = 0;
    memcpy(node.name, "BINARY.BIN", sizeof("BINARY.BIN"));
    assert(editekfs_write_node(7, &node));
    assert(editekfs_write_file(7, payload, sizeof(payload)));
    assert(editekfs_read_node(7, &node));
    assert(node.file_size == sizeof(payload));
    assert(node.data_sectors == 3);
    assert(node.data_lba >= 66);
    assert(node.data_checksum_magic == EDITEKFS_DATA_CHECKSUM_MAGIC);
    assert(node.data_checksum != 0);

    size_t read = 0;
    memset(output, 0, sizeof(output));
    assert(editekfs_read_file(7, 0, output, sizeof(output), &read));
    assert(read == sizeof(payload));
    assert(memcmp(output, payload, sizeof(payload)) == 0);

    /* A read crossing sector boundaries and ending at EOF is bounded. */
    memset(output, 0, sizeof(output));
    assert(editekfs_read_file(7, 500, output, 1200, &read));
    assert(read == 1000);
    assert(memcmp(output, payload + 500, read) == 0);
    assert(!editekfs_read_file(7, sizeof(payload) + 1u, output, 1, &read));

    assert(editekfs_mount(device));
    assert(editekfs_read_file(7, 0, output, sizeof(output), &read));
    assert(read == sizeof(payload));
    assert(memcmp(output, payload, sizeof(payload)) == 0);

    editekfs_node_t copy_node = {0};
    copy_node.type = 2;
    copy_node.parent = 0;
    memcpy(copy_node.name, "COPY.BIN", sizeof("COPY.BIN"));
    assert(editekfs_write_node(9, &copy_node));

    /* A corrupted source must not be copied into a second file. */
    uint8_t copy_corrupt_byte = disk[node.data_lba + 1u][23];
    disk[node.data_lba + 1u][23] ^= 0x20u;
    assert(!editekfs_copy_file(7, 9));
    editekfs_node_t empty_copy;
    assert(editekfs_read_node(9, &empty_copy));
    assert(empty_copy.file_size == 0 && empty_copy.data_sectors == 0);
    disk[node.data_lba + 1u][23] = copy_corrupt_byte;
    assert(editekfs_copy_file(7, 9));
    memset(output, 0, sizeof(output));
    assert(editekfs_read_file(9, 0, output, sizeof(output), &read));
    assert(read == sizeof(payload) && memcmp(output, payload, read) == 0);
    memset(&empty_copy, 0, sizeof(empty_copy));
    assert(editekfs_write_node(9, &empty_copy));

    /* A partial read must still detect corruption elsewhere in the file. */
    uint8_t saved_payload_byte = disk[node.data_lba + 2u][17];
    disk[node.data_lba + 2u][17] ^= 0x80u;
    read = 99;
    assert(!editekfs_read_file(7, 0, output, 1, &read));
    assert(read == 0);
    disk[node.data_lba + 2u][17] = saved_payload_byte;
    assert(editekfs_read_file(7, 0, output, 1, &read));
    assert(read == 1 && output[0] == payload[0]);

    /* Payload-checksum metadata is itself covered by the node checksum. */
    test_node_sector_t saved_node;
    memcpy(&saved_node, &disk[2u + 7u][0], sizeof(saved_node));
    disk[2u + 7u][offsetof(test_node_sector_t, data_checksum)] ^= 1u;
    editekfs_node_t damaged;
    assert(!editekfs_read_node(7, &damaged));
    memcpy(&disk[2u + 7u][0], &saved_node, sizeof(saved_node));

    /* Metadata read succeeds, then the payload-sector read is forced to fail. */
    reads_before_failure = 1;
    assert(!editekfs_read_file(7, 0, output, sizeof(output), &read));
    reads_before_failure = -1;
}

static void test_extents_and_failed_replacement(block_device_t *device) {
    (void)device;
    static uint8_t first[1500];
    static uint8_t second[1024];
    static uint8_t replacement[2000];
    static uint8_t output[1500];
    editekfs_node_t a, b;
    for (size_t i = 0; i < sizeof(first); ++i) first[i] = (uint8_t)(i ^ 0xA5u);
    for (size_t i = 0; i < sizeof(second); ++i) second[i] = (uint8_t)(i ^ 0x5Au);
    memset(replacement, 0xCC, sizeof(replacement));

    assert(editekfs_write_file(7, first, sizeof(first)));
    memset(&b, 0, sizeof(b));
    b.type = 2;
    b.parent = 0;
    memcpy(b.name, "SECOND.BIN", sizeof("SECOND.BIN"));
    assert(editekfs_write_node(8, &b));
    assert(editekfs_write_file(8, second, sizeof(second)));

    assert(editekfs_read_node(7, &a));
    assert(editekfs_read_node(8, &b));
    assert(!((a.data_lba < b.data_lba + b.data_sectors) &&
             (b.data_lba < a.data_lba + a.data_sectors)));

    editekfs_node_t overlapping = b;
    overlapping.data_lba = a.data_lba;
    overlapping.data_sectors = a.data_sectors;
    assert(!editekfs_write_node(8, &overlapping));

    /* Fail after one new sector is written: old metadata and data stay live. */
    writes_before_failure = 1;
    assert(!editekfs_write_file(7, replacement, sizeof(replacement)));
    writes_before_failure = -1;
    size_t read = 0;
    assert(editekfs_read_file(7, 0, output, sizeof(output), &read));
    assert(read == sizeof(first));
    assert(memcmp(output, first, sizeof(first)) == 0);

    /* Replacing a long file with short binary data releases its old extent. */
    uint8_t short_data[37];
    for (size_t i = 0; i < sizeof(short_data); ++i)
        short_data[i] = (uint8_t)(i * 11u);
    assert(editekfs_write_file(7, short_data, sizeof(short_data)));
    assert(editekfs_read_node(7, &a));
    assert(a.file_size == sizeof(short_data));
    assert(a.data_lba == 0 && a.data_sectors == 0);
    uint8_t short_out[37];
    assert(editekfs_read_file(7, 0, short_out, sizeof(short_out), &read));
    assert(read == sizeof(short_data));
    assert(memcmp(short_out, short_data, sizeof(short_data)) == 0);
}

static void test_data_flush_failure_preserves_previous_file(void) {
    static uint8_t original[700];
    static uint8_t replacement[900];
    static uint8_t output[900];
    editekfs_node_t node = {0};
    for (size_t i = 0; i < sizeof(original); ++i)
        original[i] = (uint8_t)(i * 13u + 7u);
    memset(replacement, 0xD3, sizeof(replacement));
    node.type = 2;
    node.parent = 0;
    memcpy(node.name, "FLUSH.BIN", sizeof("FLUSH.BIN"));
    assert(editekfs_write_node(10, &node));
    assert(editekfs_write_file(10, original, sizeof(original)));

    flushes_before_failure = 0;
    assert(!editekfs_write_file(10, replacement, sizeof(replacement)));
    flushes_before_failure = -1;

    size_t read = 0;
    memset(output, 0, sizeof(output));
    assert(editekfs_read_file(10, 0, output, sizeof(output), &read));
    assert(read == sizeof(original));
    assert(memcmp(output, original, sizeof(original)) == 0);

    memset(&node, 0, sizeof(node));
    assert(editekfs_write_node(10, &node));
}

static void test_best_fit_extent_allocation(block_device_t *device) {
    uint8_t two_sectors[1024], five_sectors[2560];
    uint8_t one_sector[512], three_sectors[1536];
    uint8_t output[1024];
    for(size_t i=0;i<sizeof(two_sectors);i++) two_sectors[i]=(uint8_t)(i*3u+1u);
    for(size_t i=0;i<sizeof(five_sectors);i++) five_sectors[i]=(uint8_t)(i*5u+7u);
    for(size_t i=0;i<sizeof(one_sector);i++) one_sector[i]=(uint8_t)(i*7u+9u);
    for(size_t i=0;i<sizeof(three_sectors);i++) three_sectors[i]=(uint8_t)(i*11u+13u);

    assert(editekfs_format(device));
    editekfs_node_t root={0};
    root.type=1; root.parent=-1;
    memcpy(root.name,"EDITEK",sizeof("EDITEK"));
    assert(editekfs_write_node(0,&root));
    editekfs_node_t node={0};
    node.type=2; node.parent=0;
    memcpy(node.name,"TWO.BIN",sizeof("TWO.BIN"));
    assert(editekfs_write_node(7,&node));
    assert(editekfs_write_file(7,two_sectors,sizeof(two_sectors)));
    assert(editekfs_read_node(7,&node));
    uint64_t first_lba=node.data_lba;

    memset(&node,0,sizeof(node));
    node.type=2; node.parent=0;
    memcpy(node.name,"FIVE.BIN",sizeof("FIVE.BIN"));
    assert(editekfs_write_node(8,&node));
    assert(editekfs_write_file(8,five_sectors,sizeof(five_sectors)));
    assert(editekfs_read_node(8,&node));
    uint64_t larger_gap_lba=node.data_lba;

    memset(&node,0,sizeof(node));
    node.type=2; node.parent=0;
    memcpy(node.name,"ONE.BIN",sizeof("ONE.BIN"));
    assert(editekfs_write_node(9,&node));
    assert(editekfs_write_file(9,one_sector,sizeof(one_sector)));
    assert(editekfs_read_node(9,&node));
    assert(node.data_lba==larger_gap_lba+5u);

    memset(&node,0,sizeof(node));
    node.type=2; node.parent=0;
    memcpy(node.name,"THREE.BIN",sizeof("THREE.BIN"));
    assert(editekfs_write_node(10,&node));
    assert(editekfs_write_file(10,three_sectors,sizeof(three_sectors)));
    assert(editekfs_read_node(10,&node));
    uint64_t smaller_gap_lba=node.data_lba;
    assert(larger_gap_lba==first_lba+2u);
    assert(smaller_gap_lba==larger_gap_lba+6u);

    /* A live guard extent keeps the three-sector gap separate from the tail. */
    memset(&node,0,sizeof(node));
    node.type=2; node.parent=0;
    memcpy(node.name,"GUARD.BIN",sizeof("GUARD.BIN"));
    assert(editekfs_write_node(11,&node));
    assert(editekfs_write_file(11,one_sector,sizeof(one_sector)));
    assert(editekfs_read_node(11,&node));
    assert(node.data_lba==smaller_gap_lba+3u);

    /* Free a five-sector gap and a later three-sector gap. */
    editekfs_node_t empty={0};
    assert(editekfs_write_node(8,&empty));
    assert(editekfs_write_node(10,&empty));

    memset(&node,0,sizeof(node));
    node.type=2; node.parent=0;
    memcpy(node.name,"BESTFIT.BIN",sizeof("BESTFIT.BIN"));
    assert(editekfs_write_node(12,&node));
    assert(editekfs_write_file(12,two_sectors,sizeof(two_sectors)));
    assert(editekfs_read_node(12,&node));
    assert(node.data_lba==smaller_gap_lba);
    assert(node.data_lba!=larger_gap_lba);

    size_t read=0;
    assert(editekfs_read_file(12,0,output,sizeof(output),&read));
    assert(read==sizeof(two_sectors));
    assert(memcmp(output,two_sectors,sizeof(two_sectors))==0);
    assert(editekfs_mount(device));
}

static void test_capacity_and_version_rejection(block_device_t *device) {
    static uint8_t too_large[(MOCK_SECTORS - 66u + 1u) * BLOCKDEV_SECTOR_SIZE];
    memset(too_large, 0xA7, sizeof(too_large));
    assert(!editekfs_write_file(7, too_large, sizeof(too_large)));

    /* Version 1 volumes are rejected, never silently reinterpreted as v2. */
    uint32_t saved_version;
    memcpy(&saved_version, &disk[1][8], sizeof(saved_version));
    uint32_t old_version = 1;
    memcpy(&disk[1][8], &old_version, sizeof(old_version));
    assert(!editekfs_mount(device));
    memcpy(&disk[1][8], &saved_version, sizeof(saved_version));
    assert(editekfs_mount(device));

    /* A corrupted extent field invalidates the node checksum and mount. */
    uint8_t saved_extent_byte = disk[2u + 12u][40];
    disk[2u + 12u][40] ^= 0x01u;
    assert(!editekfs_mount(device));
    disk[2u + 12u][40] = saved_extent_byte;
    assert(editekfs_mount(device));

    /* Even a validly checksummed node cannot claim another file's extent. */
    test_node_sector_t saved_node8, overlapping_node;
    memcpy(&saved_node8, &disk[2u + 8u][0], sizeof(saved_node8));
    memcpy(&overlapping_node, &disk[2u + 12u][0], sizeof(overlapping_node));
    memset(overlapping_node.name, 0, sizeof(overlapping_node.name));
    memcpy(overlapping_node.name, "OVERLAP.BIN", sizeof("OVERLAP.BIN"));
    overlapping_node.checksum = test_node_checksum(&overlapping_node);
    memcpy(&disk[2u + 8u][0], &overlapping_node, sizeof(overlapping_node));
    assert(!editekfs_mount(device));
    memcpy(&disk[2u + 8u][0], &saved_node8, sizeof(saved_node8));
    assert(editekfs_mount(device));

    /* Orphaned nodes and directory cycles must not mount as a usable volume. */
    editekfs_node_t invalid={0};
    invalid.type=2; invalid.parent=63;
    memcpy(invalid.name,"ORPHAN.BIN",sizeof("ORPHAN.BIN"));
    assert(editekfs_write_node(13,&invalid));
    assert(!editekfs_mount(device));
    /* A rejected mount clears the mounted handle; repair the test image. */
    memset(&disk[2u + 13u][0],0,BLOCKDEV_SECTOR_SIZE);
    assert(editekfs_mount(device));

    editekfs_node_t cycle_a={0}, cycle_b={0};
    cycle_a.type=1; cycle_a.parent=14;
    memcpy(cycle_a.name,"CYCLE_A",sizeof("CYCLE_A"));
    cycle_b.type=1; cycle_b.parent=13;
    memcpy(cycle_b.name,"CYCLE_B",sizeof("CYCLE_B"));
    assert(editekfs_write_node(13,&cycle_a));
    assert(editekfs_write_node(14,&cycle_b));
    assert(!editekfs_mount(device));
    /* Repair both raw node sectors after the failed mount unmounts. */
    memset(&disk[2u + 13u][0],0,BLOCKDEV_SECTOR_SIZE);
    memset(&disk[2u + 14u][0],0,BLOCKDEV_SECTOR_SIZE);
    assert(editekfs_mount(device));

    /* Sibling names must remain unique for unambiguous path lookup. */
    editekfs_node_t duplicate={0};
    duplicate.type=2; duplicate.parent=0;
    memcpy(duplicate.name,"BESTFIT.BIN",sizeof("BESTFIT.BIN"));
    assert(editekfs_write_node(13,&duplicate));
    assert(!editekfs_mount(device));
    memset(&disk[2u + 13u][0],0,BLOCKDEV_SECTOR_SIZE);
    assert(editekfs_mount(device));

    /* A volume without its root directory is not a usable filesystem. */
    uint8_t saved_root[BLOCKDEV_SECTOR_SIZE];
    memcpy(saved_root,disk[2u],sizeof(saved_root));
    memset(disk[2u],0,BLOCKDEV_SECTOR_SIZE);
    assert(!editekfs_mount(device));
    memcpy(disk[2u],saved_root,sizeof(saved_root));
    assert(editekfs_mount(device));

    /* Invalid path components must not enter the mounted namespace. */
    editekfs_node_t invalid_name={0};
    invalid_name.type=2; invalid_name.parent=0;
    memcpy(invalid_name.name,"BAD/NAME",sizeof("BAD/NAME"));
    assert(!editekfs_write_node(13,&invalid_name));

    /* Corrupt a checksummed on-disk node to verify mount-time rejection too. */
    editekfs_node_t valid_name={0};
    valid_name.type=2; valid_name.parent=0;
    memcpy(valid_name.name,"SAFE.BIN",sizeof("SAFE.BIN"));
    assert(editekfs_write_node(13,&valid_name));
    test_node_sector_t corrupt_name;
    memcpy(&corrupt_name,&disk[2u + 13u][0],sizeof(corrupt_name));
    memset(corrupt_name.name,0,sizeof(corrupt_name.name));
    memcpy(corrupt_name.name,"BAD/NAME",sizeof("BAD/NAME"));
    corrupt_name.checksum=test_node_checksum(&corrupt_name);
    memcpy(&disk[2u + 13u][0],&corrupt_name,sizeof(corrupt_name));
    assert(!editekfs_mount(device));
    memset(&disk[2u + 13u][0],0,BLOCKDEV_SECTOR_SIZE);
    assert(editekfs_mount(device));

    /* Clearing a live node's magic must not silently free its data slot. */
    editekfs_node_t live_node={0};
    live_node.type=2u; live_node.parent=0;
    memcpy(live_node.name,"MAGIC.BIN",sizeof("MAGIC.BIN"));
    assert(editekfs_write_node(13u,&live_node));
    uint32_t saved_node_magic;
    memcpy(&saved_node_magic,&disk[2u + 13u][0],sizeof(saved_node_magic));
    memset(&disk[2u + 13u][0],0,sizeof(saved_node_magic));
    assert(!editekfs_mount(device));
    memcpy(&disk[2u + 13u][0],&saved_node_magic,sizeof(saved_node_magic));
    assert(editekfs_mount(device));
    editekfs_node_t empty_node={0};
    assert(editekfs_write_node(13u,&empty_node));
    assert(editekfs_mount(device));
}

static void test_v1_header_probe(void) {
    test_make_v1_volume(migration_source_disk);
    block_device_t source = {
        "legacy-v1", MOCK_SECTORS, mock_read, mock_write, mock_flush,
        migration_source_disk
    };
    assert(editekfs_is_v1(&source));

    uint32_t version = 2;
    memcpy(&migration_source_disk[1][8], &version, sizeof(version));
    assert(!editekfs_is_v1(&source));
    version = 1;
    memcpy(&migration_source_disk[1][8], &version, sizeof(version));

    uint8_t saved_magic = migration_source_disk[1][0];
    migration_source_disk[1][0] ^= 0xFFu;
    assert(!editekfs_is_v1(&source));
    migration_source_disk[1][0] = saved_magic;

    reads_before_failure = 0;
    assert(!editekfs_is_v1(&source));
    reads_before_failure = -1;
}

static void test_safe_v1_copy_migration(void) {
    test_make_v1_volume(migration_source_disk);
    block_device_t v1_probe = {
        "legacy-v1", MOCK_SECTORS, mock_read, mock_write, mock_flush,
        migration_source_disk
    };
    assert(!editekfs_is_v2(&v1_probe));
    assert(editekfs_is_v1(&v1_probe));
    memset(migration_destination_disk, 0xA5, sizeof(migration_destination_disk));
    block_device_t source = {
        "legacy-v1", MOCK_SECTORS, mock_read, mock_write, mock_flush,
        migration_source_disk
    };
    block_device_t destination = {
        "new-v2", MOCK_SECTORS, mock_read, mock_write, mock_flush,
        migration_destination_disk
    };
    uint8_t original_root[BLOCKDEV_SECTOR_SIZE];
    memcpy(original_root, migration_source_disk[2], sizeof(original_root));

    assert(editekfs_migrate_v1(&source, &destination));
    assert(editekfs_is_mounted());
    editekfs_node_t node;
    assert(editekfs_read_node(0, &node));
    assert(node.type == 1 && node.parent == -1);
    assert(strcmp(node.name, "EDITEK") == 0);
    assert(editekfs_read_node(2, &node));
    assert(node.type == 2 && node.parent == 1);
    assert(strcmp(node.name, "WELCOME.TXT") == 0);
    assert(node.file_size == strlen("LEGACY EDITEK DATA"));
    assert(node.data_checksum_magic == EDITEKFS_DATA_CHECKSUM_MAGIC);
    char content[64] = {0};
    size_t read = 0;
    assert(editekfs_read_file(2, 0, content, sizeof(content), &read));
    assert(read == strlen("LEGACY EDITEK DATA"));
    assert(memcmp(content, "LEGACY EDITEK DATA", read) == 0);

    /* Migration is copy-based: source v1 metadata remains unchanged. */
    assert(memcmp(original_root, migration_source_disk[2],
                  sizeof(original_root)) == 0);
    test_v1_super_t source_super;
    memcpy(&source_super, migration_source_disk[1], sizeof(source_super));
    assert(source_super.version == 1);
    uint32_t destination_version = 0;
    memcpy(&destination_version, migration_destination_disk[1] + 8,
           sizeof(destination_version));
    assert(destination_version == EDITEKFS_VERSION);
    assert(!editekfs_migrate_v1(&source, &source));
}

static void test_v1_migration_rejects_corruption_and_preserves_source(void) {
    test_make_v1_volume(migration_source_disk);
    memset(migration_destination_disk, 0x5A, sizeof(migration_destination_disk));
    block_device_t source = {
        "legacy-v1", MOCK_SECTORS, mock_read, mock_write, mock_flush,
        migration_source_disk
    };
    block_device_t destination = {
        "new-v2", MOCK_SECTORS, mock_read, mock_write, mock_flush,
        migration_destination_disk
    };
    uint8_t saved = migration_source_disk[4][20];
    migration_source_disk[4][20] ^= 0x01u;
    assert(!editekfs_migrate_v1(&source, &destination));
    assert(migration_destination_disk[1][0] == 0x5Au);
    migration_source_disk[4][20] = saved;

    /* A destination must be readable as well as writable before formatting. */
    block_device_t write_only_destination = destination;
    write_only_destination.read = NULL;
    assert(!editekfs_migrate_v1(&source, &write_only_destination));
    assert(migration_destination_disk[1][0] == 0x5Au);

    /* Aliases of the same backing volume are rejected. */
    block_device_t source_alias = source;
    assert(!editekfs_migrate_v1(&source, &source_alias));
    assert(migration_destination_disk[1][0] == 0x5Au);

    /* Parent cycles and duplicate sibling names are rejected pre-format. */
    test_make_v1_volume(migration_source_disk);
    test_v1_node_sector_t bad_node;
    memcpy(&bad_node, migration_source_disk[3], sizeof(bad_node));
    bad_node.parent = 3;
    bad_node.checksum = test_v1_checksum(&bad_node);
    memcpy(migration_source_disk[3], &bad_node, sizeof(bad_node));
    assert(!editekfs_migrate_v1(&source, &destination));
    assert(migration_destination_disk[1][0] == 0x5Au);

    test_make_v1_volume(migration_source_disk);
    memset(&bad_node, 0, sizeof(bad_node));
    bad_node.magic = 0x45444E31u;
    bad_node.type = 2;
    bad_node.parent = 1;
    memcpy(bad_node.name, "WELCOME.TXT", sizeof("WELCOME.TXT"));
    memcpy(bad_node.content, "DUPLICATE", sizeof("DUPLICATE"));
    bad_node.checksum = test_v1_checksum(&bad_node);
    memcpy(migration_source_disk[2 + 5], &bad_node, sizeof(bad_node));
    assert(!editekfs_migrate_v1(&source, &destination));
    assert(migration_destination_disk[1][0] == 0x5Au);

    /* Destination capacity is checked before any formatting writes. */
    block_device_t too_small_destination = destination;
    too_small_destination.sector_count = 66u;
    assert(!editekfs_migrate_v1(&source, &too_small_destination));
    assert(migration_destination_disk[1][0] == 0x5Au);

    test_make_v1_volume(migration_source_disk);
    /* A destination write failure cannot damage the validated v1 source. */
    writes_before_failure = 0;
    assert(!editekfs_migrate_v1(&source, &destination));
    writes_before_failure = -1;
    test_v1_super_t super;
    memcpy(&super, migration_source_disk[1], sizeof(super));
    assert(super.version == 1);
    assert(editekfs_migrate_v1(&source, &destination));
}

int main(void) {
    block_device_t device = {
        "mock", MOCK_SECTORS, mock_read, mock_write, mock_flush, NULL
    };
    memset(disk, 0, sizeof(disk));
    test_install_failure_invalidates_superblock(&device);
    test_inline_nodes_and_mount(&device);
    test_install_tree(&device);
    test_binary_multisector_roundtrip(&device);
    test_extents_and_failed_replacement(&device);
    test_best_fit_extent_allocation(&device);
    test_data_flush_failure_preserves_previous_file();
    test_capacity_and_version_rejection(&device);
    test_v1_header_probe();
    test_safe_v1_copy_migration();
    test_v1_migration_rejects_corruption_and_preserves_source();
    return 0;
}
