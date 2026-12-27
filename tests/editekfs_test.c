#include "editekfs.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define MOCK_SECTORS 128u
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
    editekfs_node_t in = {2, 0, "HELLO.TXT", "EDITEK DISK DATA"};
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
    return 0;
}
