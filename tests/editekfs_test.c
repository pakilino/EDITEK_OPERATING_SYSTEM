#include "editekfs.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define MOCK_SECTORS 128u
#define FS_NODE_LBA_TEST 2u
static uint8_t disk[MOCK_SECTORS][BLOCKDEV_SECTOR_SIZE];
static int mock_read(block_device_t *d, uint64_t lba, uint32_t count, void *buffer) {
    (void)d;
    memcpy(buffer, &disk[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int mock_write(block_device_t *d, uint64_t lba, uint32_t count, const void *buffer) {
    (void)d;
    memcpy(&disk[lba][0], buffer, (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int mock_flush(block_device_t *d) { (void)d; return 1; }

int main(void) {
    block_device_t dev = {"mock", MOCK_SECTORS, mock_read, mock_write, mock_flush, 0};
    editekfs_node_t in = {
        .type = 2, .parent = 0,
        .name = "HELLO.TXT", .content = "EDITEK DISK DATA"
    };
    editekfs_node_t out;
    memset(disk, 0, sizeof(disk));
    assert(!editekfs_mount(&dev));
    assert(editekfs_format(&dev));
    assert(editekfs_is_mounted());
    assert(editekfs_write_node(3, &in));
    assert(editekfs_read_node(3, &out));
    assert(out.type == 2 && out.parent == 0);
    assert(strcmp(out.name, "HELLO.TXT") == 0);
    assert(strcmp(out.content, "EDITEK DISK DATA") == 0);

    /* Simulate a reboot by dropping the in-memory mount and mounting again. */
    assert(editekfs_mount(&dev));
    memset(&out, 0, sizeof(out));
    assert(editekfs_read_node(3, &out));
    assert(strcmp(out.content, "EDITEK DISK DATA") == 0);

    /* Corrupt a record and require the filesystem to reject it. */
    disk[2u + 3u][10] ^= 0x01u;
    assert(!editekfs_read_node(3, &out));

    /* Explicit install seeds a usable root tree; mount alone never formats. */
    memset(disk, 0, sizeof(disk));
    assert(!editekfs_mount(&dev));
    assert(editekfs_install(&dev));
    assert(editekfs_read_node(0, &out));
    assert(out.type == 1 && out.parent == -1);
    assert(strcmp(out.name, "EDITEK") == 0);
    assert(editekfs_read_node(2, &out));
    assert(out.type == 2 && out.parent == 1);
    assert(strcmp(out.name, "WELCOME.TXT") == 0);
    assert(strcmp(out.content, "WELCOME TO EDITEK OS.") == 0);
    assert(editekfs_mount(&dev));
    assert(editekfs_read_node(6, &out));
    assert(strcmp(out.name, "SAMPLE.TXT") == 0);

    /* Large binary file data is stored in sectors outside the node table. */
    editekfs_node_t app = {0};
    app.type = 2u; app.parent = 0;
    strcpy(app.name, "APP.EDX");
    assert(editekfs_write_node(7, &app));
    uint8_t payload[1500], recovered[1500];
    for (size_t i = 0; i < sizeof(payload); ++i)
        payload[i] = (uint8_t)((i * 37u) & 0xFFu);
    assert(editekfs_file_write(7, payload, sizeof(payload)));
    assert(editekfs_read_node(7, &out));
    assert(out.file_size == sizeof(payload));
    assert(out.data_lba >= 66u && out.data_sectors == 3u);
    uint64_t first_extent = out.data_lba;
    memset(recovered, 0, sizeof(recovered));
    assert(editekfs_file_read(7, 0, recovered, sizeof(recovered)));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);
    assert(!editekfs_file_read(7, sizeof(payload) - 1u, recovered, 2u));

    /* A replacement is committed to a new extent before the old one is freed. */
    for (size_t i = 0; i < sizeof(payload); ++i)
        payload[i] ^= 0x5Au;
    assert(editekfs_file_write(7, payload, sizeof(payload)));
    assert(editekfs_read_node(7, &out));
    assert(out.data_lba != first_extent);
    assert(editekfs_mount(&dev));
    assert(editekfs_read_node(7, &out));
    assert(editekfs_file_read(7, 0, recovered, sizeof(recovered)));
    assert(memcmp(payload, recovered, sizeof(payload)) == 0);

    editekfs_node_t second = {0};
    second.type = 2u; second.parent = 0;
    strcpy(second.name, "SECOND.BIN");
    assert(editekfs_write_node(8, &second));
    uint8_t second_data[700];
    memset(second_data, 0xA5, sizeof(second_data));
    assert(editekfs_file_write(8, second_data, sizeof(second_data)));
    assert(editekfs_read_node(8, &out));
    assert(out.data_lba == first_extent); /* the replaced extent is reusable */

    uint8_t too_large[63u * BLOCKDEV_SECTOR_SIZE];
    memset(too_large, 0xCC, sizeof(too_large));
    assert(!editekfs_file_write(8, too_large, sizeof(too_large)));
    assert(editekfs_read_node(8, &out));
    assert(out.file_size == sizeof(second_data));

    /* Extent metadata has its own checksum and is validated at mount. */
    disk[FS_NODE_LBA_TEST + 7u][204] ^= 0x01u;
    assert(!editekfs_read_node(7, &out));
    assert(!editekfs_mount(&dev));
    return 0;
}
