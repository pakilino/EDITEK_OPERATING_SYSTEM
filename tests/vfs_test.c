#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vfs.h"

void boot_diag(const char *message) { (void)message; }
void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

int main(void) {
    vfs_init();
    int root = vfs_root();
    assert(root == 0);
    assert(vfs_child_count(root) == 3);

    int docs = vfs_child_at(root, 0);
    assert(docs >= 0);
    int welcome = vfs_child_at(docs, 0);
    assert(welcome >= 0);
    assert(vfs_find_path("/DOCUMENTS/WELCOME.TXT") == welcome);
    assert(vfs_find_path("/SYSTEM/README.TXT") >= 0);
    assert(vfs_find_path("DOCUMENTS/WELCOME.TXT") == -1);
    assert(vfs_find_path("/DOCUMENTS/../SYSTEM") == -1);
    assert(vfs_find_path("/DOCUMENTS/") == docs);

    char contents[ VFS_CONTENT_MAX ];
    size_t length = vfs_read_file(welcome, contents, sizeof(contents));
    assert(length > 0);
    assert(strstr(contents, "WELCOME TO EDITEK OS") != NULL);
    char binary_contents[32] = {0};
    assert(vfs_read_binary_file(welcome, 0, binary_contents, 8u) == 8u);
    assert(memcmp(binary_contents, "WELCOME ", 8u) == 0);
    assert(vfs_write_binary_file(welcome, 8u, "APP", 3u) == 3u);
    memset(binary_contents, 0, sizeof(binary_contents));
    assert(vfs_read_binary_file(welcome, 8u, binary_contents, 3u) == 3u);
    assert(memcmp(binary_contents, "APP", 3u) == 0);
    uint64_t file_size = 0;
    assert(vfs_file_size(welcome, &file_size));
    assert(file_size > 12u);
    assert(vfs_truncate_file(welcome, 8u));
    assert(vfs_file_size(welcome, &file_size) && file_size == 8u);
    assert(vfs_truncate_file(welcome, 12u));
    assert(vfs_file_size(welcome, &file_size) && file_size == 12u);
    memset(binary_contents, 0xFF, sizeof(binary_contents));
    assert(vfs_read_binary_file(welcome, 8u, binary_contents, 4u) == 4u);
    for (size_t i = 0; i < 4u; ++i) assert(binary_contents[i] == 0u);
    assert(vfs_truncate_file(welcome, 0u));
    assert(vfs_file_size(welcome, &file_size) && file_size == 0u);
    const uint8_t ram_binary[4] = {'A', 0u, 'B', 'C'};
    assert(vfs_write_binary_file(welcome, 0u, ram_binary,
                                 sizeof(ram_binary)) == sizeof(ram_binary));
    assert(vfs_file_size(welcome, &file_size) &&
           file_size == sizeof(ram_binary));
    memset(binary_contents, 0xFF, sizeof(binary_contents));
    assert(vfs_read_binary_file(welcome, 0u, binary_contents,
                                sizeof(ram_binary)) == sizeof(ram_binary));
    assert(memcmp(binary_contents, ram_binary, sizeof(ram_binary)) == 0);
    int binary_copy = vfs_copy_file(welcome, docs, "BINARY_COPY.BIN");
    assert(binary_copy >= 0);
    assert(vfs_file_size(binary_copy, &file_size) &&
           file_size == sizeof(ram_binary));
    memset(binary_contents, 0xFF, sizeof(binary_contents));
    assert(vfs_read_binary_file(binary_copy, 0u, binary_contents,
                                sizeof(ram_binary)) == sizeof(ram_binary));
    assert(memcmp(binary_contents, ram_binary, sizeof(ram_binary)) == 0);
    assert(vfs_delete(binary_copy));

    assert(vfs_write_file(welcome, "PERSISTENCE TEST CONTENT"));
    memset(contents, 0, sizeof(contents));
    assert(vfs_read_file(welcome, contents, sizeof(contents)) == 24);
    assert(strcmp(contents, "PERSISTENCE TEST CONTENT") == 0);

    int copied = vfs_copy_file(welcome, root, "COPY.TXT");
    assert(copied >= 0);
    assert(vfs_get(copied)->type == VFS_FILE);
    assert(strcmp(vfs_get(copied)->content, contents) == 0);
    assert(vfs_copy_file(welcome, root, "COPY.TXT") == -1);

    int system = vfs_child_at(root, 1);
    assert(system >= 0);
    assert(vfs_move(copied, system));
    assert(vfs_parent(copied) == system);
    assert(!vfs_move(system, copied)); /* cannot move a parent into its child */
    int duplicate = vfs_create_file(system, "WELCOME.TXT", "duplicate");
    assert(duplicate >= 0);
    assert(!vfs_move(welcome, system)); /* target name collision is rejected */

    int folder = vfs_create_directory(root, "MOVE_TEST");
    assert(folder >= 0);
    assert(vfs_move(folder, docs));
    assert(vfs_parent(folder) == docs);
    assert(vfs_move_rename(folder, system, "MOVED_DIR"));
    assert(vfs_parent(folder) == system);
    assert(strcmp(vfs_get(folder)->name, "MOVED_DIR") == 0);
    assert(!vfs_move_rename(system, folder, "CYCLE")); /* reject cycles */
    assert(!vfs_move_rename(folder, system, "WELCOME.TXT")); /* reject collision */
    assert(vfs_parent(folder) == system);
    assert(strcmp(vfs_get(folder)->name, "MOVED_DIR") == 0);

    assert(vfs_delete(copied));
    assert(vfs_get(copied) == NULL);
    assert(vfs_delete(folder));

    /* Deleted slots remain reusable even after the node table reached capacity. */
    int allocated[VFS_MAX_NODES];
    size_t allocated_count = 0;
    while (allocated_count < VFS_MAX_NODES) {
        char name[ VFS_NAME_MAX + 1 ];
        snprintf(name, sizeof(name), "N%zu", allocated_count);
        int id = vfs_create_file(root, name, "x");
        if (id < 0) break;
        allocated[allocated_count++] = id;
    }
    assert(allocated_count > 0);
    for (size_t i = 0; i < allocated_count; ++i) assert(vfs_delete(allocated[i]));
    assert(vfs_create_file(root, "REUSED", "slot") >= 0);

    puts("EDITEK VFS tests: PASS");
    return 0;
}
