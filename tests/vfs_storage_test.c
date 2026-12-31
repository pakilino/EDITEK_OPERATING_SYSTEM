#include "vfs.h"
#include "editekfs.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define TEST_SECTORS 128u
static uint8_t disk[TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint8_t app_payload[1800];
static uint8_t app_output[1800];
static uint8_t app_replacement[900];

void boot_diag(const char *message) { (void)message; }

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

    int created = vfs_create_file(docs, "SAVED.TXT", "SURVIVES RESTART");
    assert(created >= 0);
    assert(vfs_rename(created, "RENAMED.TXT"));
    assert(vfs_write_file(created, "UPDATED ON DISK"));
    assert(vfs_delete(start));

    for (size_t i = 0; i < sizeof(app_payload); ++i)
        app_payload[i] = (uint8_t)((i * 41u) ^ (i >> 3));
    int app = vfs_create_file_data(docs, "APP.ELF", app_payload,
                                   sizeof(app_payload));
    assert(app >= 0);
    assert(vfs_get(app)->size == sizeof(app_payload));
    size_t bytes_read = 0;
    memset(app_output, 0, sizeof(app_output));
    assert(vfs_read_file_data(app, 0, app_output, sizeof(app_output),
                              &bytes_read));
    assert(bytes_read == sizeof(app_payload));
    assert(memcmp(app_output, app_payload, sizeof(app_payload)) == 0);
    assert(vfs_rename(app, "APP2.ELF"));
    assert(vfs_move(app, 0));
    int app_copy = vfs_copy_file(app, docs, "APP-COPY.ELF");
    assert(app_copy >= 0);
    assert(vfs_get(app_copy)->size == sizeof(app_payload));
    assert(vfs_copy_file(app, docs, "APP-COPY.ELF") == -1);

    int folder = vfs_create_directory(docs, "FOLDER");
    assert(folder >= 0);
    int folder_file = vfs_create_file(folder, "INNER.TXT", "COPIED DIRECTORY DATA");
    assert(folder_file >= 0);
    int folder_copy = vfs_copy_node(folder, 0, "FOLDER-COPY");
    assert(folder_copy >= 0);
    assert(vfs_find_path("/FOLDER-COPY/INNER.TXT") >= 0);

    /* Reinitialize the RAM VFS and reload the same disk image. */
    vfs_init();
    assert(vfs_attach_storage(&device));
    docs = vfs_child_at(0, 0);
    assert(docs == 1);
    assert(vfs_child_count(docs) == 3);
    created = vfs_child_at(docs, 0);
    assert(created >= 0);
    assert(strcmp(vfs_get(created)->name, "RENAMED.TXT") == 0);
    assert(vfs_read_file(created, text, sizeof(text)) == 15);
    assert(strcmp(text, "UPDATED ON DISK") == 0);
    assert(vfs_get(app) && strcmp(vfs_get(app)->name, "APP2.ELF") == 0);
    assert(vfs_parent(app) == 0);
    assert(vfs_get(app)->size == sizeof(app_payload));
    assert(vfs_get(app_copy) &&
           strcmp(vfs_get(app_copy)->name, "APP-COPY.ELF") == 0);
    assert(vfs_get(app_copy)->size == sizeof(app_payload));
    assert(vfs_parent(app_copy) == docs);
    assert(vfs_child_at(docs, 1) == app_copy);
    assert(vfs_create_file(docs, "APP-COPY.ELF", "duplicate") == -1);
    int loaded_folder = vfs_find_path("/DOCUMENTS/FOLDER");
    int loaded_folder_copy = vfs_find_path("/FOLDER-COPY");
    int loaded_inner = vfs_find_path("/FOLDER-COPY/INNER.TXT");
    assert(loaded_folder >= 0 && loaded_folder_copy >= 0 && loaded_inner >= 0);
    assert(vfs_parent(loaded_folder) == docs);
    assert(vfs_parent(loaded_folder_copy) == 0);
    assert(vfs_read_file(loaded_inner, text, sizeof(text)) == 21);
    assert(strcmp(text, "COPIED DIRECTORY DATA") == 0);
    memset(app_output, 0, sizeof(app_output));
    assert(vfs_read_file_data(app_copy, 0, app_output, sizeof(app_output),
                              &bytes_read));
    assert(bytes_read == sizeof(app_payload));
    assert(memcmp(app_output, app_payload, sizeof(app_payload)) == 0);
    memset(app_output, 0, sizeof(app_output));
    assert(vfs_read_file_data(app, 0, app_output, sizeof(app_output),
                              &bytes_read));
    assert(bytes_read == sizeof(app_payload));
    assert(memcmp(app_output, app_payload, sizeof(app_payload)) == 0);
    for (size_t i = 0; i < sizeof(app_replacement); ++i)
        app_replacement[i] = (uint8_t)(0xF0u ^ i);
    assert(vfs_write_file_data(app, app_replacement, sizeof(app_replacement)));
    assert(vfs_get(app)->size == sizeof(app_replacement));
    memset(app_output, 0, sizeof(app_output));
    assert(vfs_read_file_data(app, 0, app_output, sizeof(app_output),
                              &bytes_read));
    assert(bytes_read == sizeof(app_replacement));
    assert(memcmp(app_output, app_replacement, sizeof(app_replacement)) == 0);
    assert(vfs_copy_file(app, docs, "APP-COPY.ELF") == -1);
    assert(start == app && vfs_get(start) &&
           strcmp(vfs_get(start)->name, "APP2.ELF") == 0); /* freed slot was reused by APP.ELF */
    return 0;
}
