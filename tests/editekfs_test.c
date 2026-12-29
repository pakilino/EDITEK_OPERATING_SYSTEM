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
    uint64_t data_checksum;
    uint8_t content[EDITEKFS_CONTENT_MAX];
    uint32_t checksum;
    uint8_t reserved[512u - 4u - 1u - 2u -
                     (EDITEKFS_NAME_MAX + 1u) - 8u - 8u - 4u -
                     8u - EDITEKFS_CONTENT_MAX - 4u];
} test_node_sector_t;

_Static_assert(sizeof(test_node_sector_t) == 512u, "test node sector size");

static uint32_t test_node_checksum(const test_node_sector_t *node) {
    const uint8_t *bytes = (const uint8_t *)node;
    uint32_t hash = 2166136261u;
    size_t end = offsetof(test_node_sector_t, checksum);
    for (size_t i = 0; i < end; ++i) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}

static uint8_t disk[MOCK_SECTORS][BLOCKDEV_SECTOR_SIZE];
static int writes_before_failure = -1;
static int reads_before_failure = -1;

static int mock_read(block_device_t *device, uint64_t lba,
                     uint32_t count, void *buffer) {
    (void)device;
    if (lba > MOCK_SECTORS || count > MOCK_SECTORS - lba) return 0;
    if (reads_before_failure == 0) return 0;
    if (reads_before_failure > 0) --reads_before_failure;
    memcpy(buffer, &disk[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}

static int mock_write(block_device_t *device, uint64_t lba,
                      uint32_t count, const void *buffer) {
    (void)device;
    if (lba > MOCK_SECTORS || count > MOCK_SECTORS - lba) return 0;
    if (writes_before_failure == 0) return 0;
    if (writes_before_failure > 0) --writes_before_failure;
    memcpy(&disk[lba][0], buffer, (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}

static int mock_flush(block_device_t *device) {
    (void)device;
    return 1;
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
    assert(editekfs_is_mounted());
    assert(editekfs_write_node(3, &in));
    assert(editekfs_read_node(3, &out));
    assert(out.type == 2 && out.parent == 0);
    assert(strcmp(out.name, "HELLO.TXT") == 0);
    assert(strcmp(out.content, "EDITEK DISK DATA") == 0);
    assert(out.file_size == strlen("EDITEK DISK DATA"));

    /* Simulate reboot: the on-disk version-3 metadata must mount again. */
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

    /* Payload corruption is caught by the per-file checksum, not just metadata. */
    uint8_t saved_payload_byte = disk[node.data_lba][0];
    disk[node.data_lba][0] ^= 0x80u;
    assert(!editekfs_read_file(7, 0, output, sizeof(output), &read));
    disk[node.data_lba][0] = saved_payload_byte;
    assert(editekfs_read_file(7, 0, output, sizeof(output), &read));
    assert(read == sizeof(payload));
    assert(memcmp(output, payload, sizeof(payload)) == 0);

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

    editekfs_node_t copy = {0};
    copy.type = 2;
    copy.parent = 0;
    memcpy(copy.name, "SECOND-COPY.BIN", sizeof("SECOND-COPY.BIN"));
    assert(editekfs_write_node(9, &copy));
    assert(editekfs_copy_file(8, 9));
    uint8_t copy_out[1024];
    assert(editekfs_read_file(9, 0, copy_out, sizeof(copy_out), &read));
    assert(read == sizeof(second));
    assert(memcmp(copy_out, second, sizeof(second)) == 0);

    memset(&copy, 0, sizeof(copy));
    copy.type = 2;
    copy.parent = 0;
    memcpy(copy.name, "BAD-COPY.BIN", sizeof("BAD-COPY.BIN"));
    assert(editekfs_write_node(10, &copy));
    assert(editekfs_read_node(8, &b));
    uint8_t saved_byte = disk[b.data_lba][0];
    disk[b.data_lba][0] ^= 0x01u;
    assert(!editekfs_copy_file(8, 10));
    disk[b.data_lba][0] = saved_byte;
    assert(editekfs_read_node(10, &copy));
    assert(copy.file_size == 0 && copy.data_lba == 0 && copy.data_sectors == 0);
}

static void test_capacity_and_version_rejection(block_device_t *device) {
    static uint8_t too_large[(MOCK_SECTORS - 66u + 1u) * BLOCKDEV_SECTOR_SIZE];
    memset(too_large, 0xA7, sizeof(too_large));
    assert(!editekfs_write_file(7, too_large, sizeof(too_large)));

    /* Version 1 and 2 volumes are rejected, never reinterpreted as v3. */
    uint32_t saved_version;
    memcpy(&saved_version, &disk[1][8], sizeof(saved_version));
    uint32_t old_version = 2;
    memcpy(&disk[1][8], &old_version, sizeof(old_version));
    assert(!editekfs_mount(device));
    old_version = 1;
    memcpy(&disk[1][8], &old_version, sizeof(old_version));
    assert(!editekfs_mount(device));
    memcpy(&disk[1][8], &saved_version, sizeof(saved_version));
    assert(editekfs_mount(device));

    /* A corrupted extent field invalidates the node checksum and mount. */
    uint8_t saved_extent_byte = disk[2u + 8u][40];
    disk[2u + 8u][40] ^= 0x01u;
    assert(!editekfs_mount(device));
    disk[2u + 8u][40] = saved_extent_byte;
    assert(editekfs_mount(device));

    /* Even a validly checksummed node cannot claim another file's extent. */
    test_node_sector_t saved_node7, overlapping_node;
    memcpy(&saved_node7, &disk[2u + 7u][0], sizeof(saved_node7));
    memcpy(&overlapping_node, &disk[2u + 8u][0], sizeof(overlapping_node));
    memset(overlapping_node.name, 0, sizeof(overlapping_node.name));
    memcpy(overlapping_node.name, "OVERLAP.BIN", sizeof("OVERLAP.BIN"));
    overlapping_node.checksum = test_node_checksum(&overlapping_node);
    memcpy(&disk[2u + 7u][0], &overlapping_node, sizeof(overlapping_node));
    assert(!editekfs_mount(device));
    memcpy(&disk[2u + 7u][0], &saved_node7, sizeof(saved_node7));
    assert(editekfs_mount(device));
}

int main(void) {
    block_device_t device = {
        "mock", MOCK_SECTORS, mock_read, mock_write, mock_flush, NULL
    };
    memset(disk, 0, sizeof(disk));
    test_inline_nodes_and_mount(&device);
    test_install_tree(&device);
    test_binary_multisector_roundtrip(&device);
    test_extents_and_failed_replacement(&device);
    test_capacity_and_version_rejection(&device);
    return 0;
}
