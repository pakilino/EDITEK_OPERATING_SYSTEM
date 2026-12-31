#include "vfs.h"
#include "editekfs.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define TEST_SECTORS 256u
static uint8_t disk[TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint8_t app_payload[1800];
static uint8_t app_output[1800];
static uint8_t app_replacement[900];
static uint8_t text_payload[32768];
static uint8_t text_output[32768];
static uint64_t fail_write_lba = UINT64_MAX;

void boot_diag(const char *message) { (void)message; }

static int read_sector(block_device_t *device, uint64_t lba, uint32_t count, void *out) {
    (void)device;
    if (!out || !count || lba >= TEST_SECTORS || count > TEST_SECTORS - lba) return 0;
    memcpy(out, &disk[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int write_sector(block_device_t *device, uint64_t lba, uint32_t count, const void *in) {
    (void)device;
    if (!in || !count || lba >= TEST_SECTORS ||
        count > TEST_SECTORS - lba || lba == fail_write_lba) return 0;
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
    assert(!vfs_storage_ready());
    block_device_t read_only_device = device;
    read_only_device.write = 0;
    assert(!vfs_attach_storage(&read_only_device));
    assert(!vfs_storage_ready());
    read_only_device = device;
    read_only_device.flush = 0;
    assert(!vfs_attach_storage(&read_only_device));
    assert(!vfs_storage_ready());
    assert(vfs_attach_storage(&device));
    assert(vfs_storage_ready());
    assert(vfs_child_count(0) == 1);
    int docs = vfs_child_at(0, 0);
    assert(docs == 1);
    int start = vfs_child_at(docs, 0);
    assert(start == 2);
    char text[VFS_CONTENT_MAX];
    assert(vfs_read_file(start, text, sizeof(text)) == 9);
    assert(strcmp(text, "FROM DISK") == 0);

    /* Empty files must be creatable, readable, writable and truncatable on disk. */
    int empty = vfs_create_file_data(0, "EMPTY.TXT", 0, 0u);
    assert(empty >= 0);
    size_t empty_read = 99u;
    assert(vfs_read_file_data(empty, 0u, 0, 0u, &empty_read));
    assert(empty_read == 0u);
    const uint8_t empty_fill[] = {0x45u, 0x44u, 0x49u, 0x54u};
    assert(vfs_write_file_data(empty, empty_fill, sizeof(empty_fill)));
    uint8_t empty_check[sizeof(empty_fill)] = {0};
    assert(vfs_read_file_data(empty, 0u, empty_check,
                              sizeof(empty_check), &empty_read));
    assert(empty_read == sizeof(empty_fill));
    assert(memcmp(empty_check, empty_fill, sizeof(empty_fill)) == 0);
    assert(vfs_write_file_data(empty, 0, 0u));
    assert(vfs_get(empty)->size == 0u);
    assert(vfs_read_file_data(empty, 0u, 0, 0u, &empty_read));
    assert(empty_read == 0u);
    assert(vfs_delete(empty)); /* Keep the existing tree fixture unchanged. */

    int created = vfs_create_file(docs, "SAVED.TXT", "SURVIVES RESTART");
    assert(created >= 0);
    assert(vfs_rename(created, "RENAMED.TXT"));
    assert(vfs_write_file(created, "UPDATED ON DISK"));

    /* Failed metadata writes must roll back the in-memory VFS operation. */
    fail_write_lba = 2u + (uint64_t)created;
    assert(!vfs_rename(created, "FAILED-RENAME.TXT"));
    assert(strcmp(vfs_get(created)->name, "RENAMED.TXT") == 0);
    assert(!vfs_move(created, 0));
    assert(vfs_parent(created) == docs);
    assert(!vfs_write_file(created, "FAILED CONTENT"));
    assert(vfs_get(created)->size == sizeof("UPDATED ON DISK") - 1u);
    assert(!vfs_delete(created));
    assert(vfs_get(created) != NULL);
    assert(strcmp(vfs_get(created)->name, "RENAMED.TXT") == 0);
    fail_write_lba = UINT64_MAX;
    assert(vfs_read_file(created, text, sizeof(text)) ==
           sizeof("UPDATED ON DISK") - 1u);
    assert(strcmp(text, "UPDATED ON DISK") == 0);

    /* A failed multi-sector payload write must preserve the previous file. */
    fail_write_lba = 2u + EDITEKFS_MAX_NODES + 1u;
    assert(!vfs_write_file_data(created, text_payload, sizeof(text_payload)));
    fail_write_lba = UINT64_MAX;
    assert(vfs_get(created)->size == sizeof("UPDATED ON DISK") - 1u);
    assert(vfs_read_file(created, text, sizeof(text)) ==
           sizeof("UPDATED ON DISK") - 1u);
    assert(strcmp(text, "UPDATED ON DISK") == 0);

    /* A 32 KiB editor-sized text file must remain binary-safe and persistent. */
    for (size_t i = 0; i < sizeof(text_payload); ++i)
        text_payload[i] = (i % 40u == 39u) ? (uint8_t)'\n' :
                          (uint8_t)('A' + (i % 26u));
    assert(vfs_write_file_data(created, text_payload, sizeof(text_payload)));
    assert(vfs_get(created)->size == sizeof(text_payload));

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

    /* Fail the final copied child and verify recursive-copy rollback. */
    fail_write_lba = 2u + 7u;
    assert(vfs_copy_node(docs, 0, "DOCS-FAILED") == -1);
    fail_write_lba = UINT64_MAX;
    assert(vfs_find_path("/DOCS-FAILED") == -1);
    assert(vfs_child_count(0) == 2u);

    int docs_backup = vfs_copy_node(docs, 0, "DOCS-BACKUP");
    assert(docs_backup >= 0);
    assert(vfs_child_count(docs_backup) == 2u);

    /* Reinitialize the RAM VFS and reload the same disk image. */
    vfs_init();
    assert(!vfs_storage_ready());
    assert(vfs_attach_storage(&device));
    assert(vfs_storage_ready());
    docs = vfs_child_at(0, 0);
    assert(docs == 1);
    assert(vfs_child_count(docs) == 2);
    docs_backup = vfs_child_at(0, 2);
    assert(docs_backup >= 0);
    assert(strcmp(vfs_get(docs_backup)->name, "DOCS-BACKUP") == 0);
    assert(vfs_child_count(docs_backup) == 2u);
    int backup_small = vfs_child_at(docs_backup, 0);
    int backup_large = vfs_child_at(docs_backup, 1);
    assert(backup_small >= 0 && backup_large >= 0);
    assert(strcmp(vfs_get(backup_small)->name, "RENAMED.TXT") == 0);
    assert(strcmp(vfs_get(backup_large)->name, "APP-COPY.ELF") == 0);
    memset(text_output, 0, sizeof(text_output));
    assert(vfs_read_file_data(backup_small, 0u, text_output,
                              sizeof(text_output), &bytes_read));
    assert(bytes_read == sizeof(text_payload));
    assert(memcmp(text_output, text_payload, sizeof(text_payload)) == 0);
    memset(app_output, 0, sizeof(app_output));
    assert(vfs_read_file_data(backup_large, 0, app_output,
                              sizeof(app_output), &bytes_read));
    assert(bytes_read == sizeof(app_payload));
    assert(memcmp(app_output, app_payload, sizeof(app_payload)) == 0);
    created = vfs_child_at(docs, 0);
    assert(created >= 0);
    assert(strcmp(vfs_get(created)->name, "RENAMED.TXT") == 0);
    memset(text_output, 0, sizeof(text_output));
    assert(vfs_read_file_data(created, 0u, text_output,
                              sizeof(text_output), &bytes_read));
    assert(bytes_read == sizeof(text_payload));
    assert(memcmp(text_output, text_payload, sizeof(text_payload)) == 0);
    assert(vfs_write_file(created, "UPDATED ON DISK"));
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
    assert(vfs_get(start) == vfs_get(app));

    /* Recursive deletion must persist through a fresh VFS mount. */
    /* A failed child deletion leaves a valid partial subtree for retry. */
    fail_write_lba = 2u + 7u; /* On-disk node slot 7 in this fixture. */
    assert(!vfs_delete_tree(docs_backup));
    assert(vfs_get(docs_backup) != NULL);
    assert(vfs_child_count(docs_backup) == 1u);
    fail_write_lba = UINT64_MAX;
    assert(vfs_delete_tree(docs_backup));
    vfs_init();
    assert(!vfs_storage_ready());
    assert(vfs_attach_storage(&device));
    assert(vfs_storage_ready());
    assert(vfs_find_path("/DOCS-BACKUP") == -1);
    return 0;
}
