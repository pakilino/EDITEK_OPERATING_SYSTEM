#include "vfs.h"
#include "editekfs.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define TEST_SECTORS 128u
static uint8_t disk[TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];

void boot_diag(const char *message) { (void)message; }
void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

static int read_sector(block_device_t *device, uint64_t lba, uint32_t count, void *out) {
    (void)device;
    if (!out || !count || lba >= TEST_SECTORS || count > TEST_SECTORS - lba) return 0;
    memcpy(out, &disk[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int write_sector(block_device_t *device, uint64_t lba, uint32_t count, const void *in) {
    (void)device;
    if (!in || !count || lba >= TEST_SECTORS || count > TEST_SECTORS - lba) return 0;
    memcpy(&disk[lba][0], in, (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int flush_disk(block_device_t *device) { (void)device; return 1; }

static void seed(block_device_t *device) {
    editekfs_node_t node = {0};
    assert(editekfs_format(device));
    node.type = VFS_DIRECTORY; node.parent = -1;
    strcpy(node.name, "EDITEK");
    assert(editekfs_write_node(0, &node));
    memset(&node, 0, sizeof(node));
    node.type = VFS_DIRECTORY; node.parent = 0;
    strcpy(node.name, "DOCUMENTS");
    assert(editekfs_write_node(1, &node));
    memset(&node, 0, sizeof(node));
    node.type = VFS_FILE; node.parent = 1;
    strcpy(node.name, "START.TXT"); strcpy(node.content, "FROM DISK");
    assert(editekfs_write_node(2, &node));
}

int main(void) {
    block_device_t device = {"test", TEST_SECTORS, read_sector, write_sector, flush_disk, 0};
    memset(disk, 0, sizeof(disk));
    seed(&device);

    vfs_init();
    assert(vfs_attach_storage(&device));
    assert(vfs_child_count(0) == 1);
    int docs = vfs_child_at(0, 0);
    assert(docs == 1);
    int start = vfs_child_at(docs, 0);
    assert(start == 2);
    char text[VFS_CONTENT_MAX];
    assert(vfs_read_file(start, text, sizeof(text)) == 9);
    assert(strcmp(text, "FROM DISK") == 0);
    assert(vfs_find_path("/DOCUMENTS/START.TXT") == start);
    char disk_bytes[16] = {0};
    assert(vfs_read_binary_file(start, 0, disk_bytes, sizeof(disk_bytes)) == 9u);
    assert(memcmp(disk_bytes, "FROM DISK", 9u) == 0);

    int created = vfs_create_file(docs, "SAVED.TXT", "SURVIVES RESTART");
    assert(created >= 0);
    char created_data[32] = {0};
    assert(vfs_read_binary_file(created, 0, created_data,
                                sizeof(created_data)) == 16u);
    assert(memcmp(created_data, "SURVIVES RESTART", 16u) == 0);
    assert(vfs_write_binary_file(created, 16u, " + APPEND", 9u) == 9u);
    const uint8_t binary_suffix[3] = {0u, 0xFFu, 0x42u};
    assert(vfs_write_binary_file(created, 25u, binary_suffix,
                                 sizeof(binary_suffix)) ==
           sizeof(binary_suffix));
    uint8_t full_contents[32] = {0};
    assert(vfs_read_binary_file(created, 0, full_contents,
                                sizeof(full_contents)) == 28u);
    assert(memcmp(full_contents, "SURVIVES RESTART + APPEND", 25u) == 0);
    assert(memcmp(full_contents + 25u, binary_suffix,
                  sizeof(binary_suffix)) == 0);
    assert(vfs_move_rename(created, 0, "RENAMED.TXT"));
    assert(vfs_write_file(created, "UPDATED ON DISK"));
    assert(vfs_delete(start));

    /* Reinitialize the RAM VFS and reload the same disk image. */
    vfs_init();
    assert(vfs_attach_storage(&device));
    docs = vfs_child_at(0, 0);
    assert(docs == 1);
    assert(vfs_child_count(docs) == 0);
    created = vfs_find_path("/RENAMED.TXT");
    assert(created >= 0);
    assert(strcmp(vfs_get(created)->name, "RENAMED.TXT") == 0);
    assert(vfs_read_file(created, text, sizeof(text)) == 15);
    assert(strcmp(text, "UPDATED ON DISK") == 0);
    assert(vfs_get(2) == 0);

    /* VFS metadata edits must preserve a large binary file's disk extent. */
    memset(disk, 0, sizeof(disk));
    seed(&device);
    editekfs_node_t app = {0};
    app.type = VFS_FILE; app.parent = 1;
    strcpy(app.name, "APP.EDX");
    assert(editekfs_write_node(3, &app));
    uint8_t binary[700], binary_out[700];
    for (size_t i = 0; i < sizeof(binary); ++i)
        binary[i] = (uint8_t)(i ^ 0xD3u);
    assert(editekfs_file_write(3, binary, sizeof(binary)));
    editekfs_node_t disk_app;
    assert(editekfs_read_node(3, &disk_app));
    uint64_t app_extent = disk_app.data_lba;
    assert(disk_app.file_size == sizeof(binary) && app_extent >= 66u);

    vfs_init();
    assert(vfs_attach_storage(&device));
    assert(vfs_find_path("/DOCUMENTS/APP.EDX") == 3);
    memset(binary_out, 0, sizeof(binary_out));
    assert(vfs_read_binary_file(3, 0, binary_out, sizeof(binary_out)) ==
           sizeof(binary_out));
    assert(memcmp(binary, binary_out, sizeof(binary)) == 0);
    memset(binary_out, 0, sizeof(binary_out));
    assert(vfs_read_binary_file(3, 500u, binary_out, 200u) == 200u);
    assert(memcmp(binary_out, binary + 500u, 200u) == 0);
    uint8_t patch_bytes[200];
    memset(patch_bytes, 0xA5, sizeof(patch_bytes));
    assert(vfs_write_binary_file(3, 500u, patch_bytes,
                                 sizeof(patch_bytes)) ==
           sizeof(patch_bytes));
    memset(binary_out, 0, sizeof(binary_out));
    assert(vfs_read_binary_file(3, 500u, binary_out, 200u) == 200u);
    assert(memcmp(binary_out, patch_bytes, sizeof(patch_bytes)) == 0);
    memcpy(binary + 500u, patch_bytes, sizeof(patch_bytes));
    int binary_copy = vfs_copy_file(3, 0, "APP_COPY.EDX");
    assert(binary_copy >= 0);
    uint64_t copied_size = 0;
    assert(vfs_file_size(binary_copy, &copied_size) &&
           copied_size == sizeof(binary));
    memset(binary_out, 0, sizeof(binary_out));
    assert(vfs_read_binary_file(binary_copy, 0, binary_out,
                                sizeof(binary_out)) == sizeof(binary_out));
    assert(memcmp(binary_out, binary, sizeof(binary)) == 0);
    assert(vfs_delete(binary_copy));
    uint64_t file_size = 0;
    assert(vfs_file_size(3, &file_size) && file_size == sizeof(binary));
    assert(vfs_truncate_file(3, 300u));
    assert(vfs_file_size(3, &file_size) && file_size == 300u);
    memset(binary_out, 0, sizeof(binary_out));
    assert(vfs_read_binary_file(3, 0, binary_out, 300u) == 300u);
    assert(memcmp(binary_out, binary, 300u) == 0);
    assert(vfs_truncate_file(3, 500u));
    assert(vfs_file_size(3, &file_size) && file_size == 500u);
    memset(binary_out, 0xFF, sizeof(binary_out));
    assert(vfs_read_binary_file(3, 300u, binary_out, 200u) == 200u);
    for (size_t i = 0; i < 200u; ++i) assert(binary_out[i] == 0u);
    assert(vfs_truncate_file(3, 0u));
    assert(vfs_file_size(3, &file_size) && file_size == 0u);
    assert(vfs_read_binary_file(3, 0, binary_out, 1u) == 0u);
    assert(vfs_write_binary_file(3, 0, binary, sizeof(binary)) ==
           sizeof(binary));
    assert(vfs_rename(3, "APP_RENAMED.EDX"));
    assert(editekfs_read_node(3, &disk_app));
    assert(disk_app.file_size == sizeof(binary) && disk_app.data_lba >= 66u);
    assert(editekfs_file_read(3, 0, binary_out, sizeof(binary_out)));
    assert(memcmp(binary, binary_out, sizeof(binary)) == 0);
    assert(vfs_write_file(3, "SHORT"));
    assert(editekfs_read_node(3, &disk_app));
    assert(disk_app.file_size == 5u && disk_app.data_lba == 0u);
    char short_text[16];
    assert(editekfs_file_read(3, 0, short_text, 5u));
    assert(memcmp(short_text, "SHORT", 5u) == 0);

    /* Inline binary files must retain bytes after embedded NULs on rename
       and after a VFS remount. */
    uint8_t inline_binary[136], inline_readback[136];
    for (size_t i = 0; i < sizeof(inline_binary); ++i)
        inline_binary[i] = (uint8_t)(i * 13u);
    inline_binary[0] = 0u;
    inline_binary[32] = 0u;
    inline_binary[80] = 0u;
    int inline_node = vfs_create_file(1, "PACKAGE.MF", "");
    assert(inline_node > 0);
    assert(vfs_write_binary_file(inline_node, 0, inline_binary,
                                 sizeof(inline_binary)) ==
           sizeof(inline_binary));
    assert(vfs_rename(inline_node, "PACKAGE.NEW"));
    memset(inline_readback, 0, sizeof(inline_readback));
    assert(vfs_read_binary_file(inline_node, 0, inline_readback,
                                sizeof(inline_readback)) ==
           sizeof(inline_readback));
    assert(memcmp(inline_binary, inline_readback,
                  sizeof(inline_binary)) == 0);
    vfs_init();
    assert(vfs_attach_storage(&device));
    inline_node = vfs_find_path("/DOCUMENTS/PACKAGE.NEW");
    assert(inline_node > 0);
    memset(inline_readback, 0, sizeof(inline_readback));
    assert(vfs_read_binary_file(inline_node, 0, inline_readback,
                                sizeof(inline_readback)) ==
           sizeof(inline_readback));
    assert(memcmp(inline_binary, inline_readback,
                  sizeof(inline_binary)) == 0);

    /* A corrupt pair of directories must not create an endless parent chain. */
    memset(disk, 0, sizeof(disk));
    assert(editekfs_format(&device));
    editekfs_node_t node = {0};
    node.type = VFS_DIRECTORY; node.parent = -1;
    strcpy(node.name, "EDITEK");
    assert(editekfs_write_node(0, &node));
    memset(&node, 0, sizeof(node));
    node.type = VFS_DIRECTORY; node.parent = 2;
    strcpy(node.name, "LOOP_A");
    assert(editekfs_write_node(1, &node));
    memset(&node, 0, sizeof(node));
    node.type = VFS_DIRECTORY; node.parent = 1;
    strcpy(node.name, "LOOP_B");
    assert(editekfs_write_node(2, &node));
    vfs_init();
    assert(!vfs_attach_storage(&device));
    return 0;
}
