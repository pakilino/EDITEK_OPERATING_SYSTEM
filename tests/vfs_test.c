#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "vfs.h"

void boot_diag(const char *message) { (void)message; }

int main(void) {
    vfs_init();
    int root = vfs_root();
    assert(root == 0);
    assert(vfs_child_count(root) == 3);

    uint8_t raw_data[32], raw_out[32];
    for (size_t i = 0; i < sizeof(raw_data); ++i)
        raw_data[i] = (uint8_t)(i % 3u == 0 ? 0 : (i * 17u));
    int raw_file = vfs_create_file_data(root, "RAW.BIN", raw_data,
                                        sizeof(raw_data));
    assert(raw_file >= 0);
    assert(vfs_get(raw_file)->size == sizeof(raw_data));
    size_t raw_read = 0;
    memset(raw_out, 0xFF, sizeof(raw_out));
    assert(vfs_read_file_data(raw_file, 0, raw_out, sizeof(raw_out), &raw_read));
    assert(raw_read == sizeof(raw_data));
    assert(memcmp(raw_out, raw_data, sizeof(raw_data)) == 0);

    int docs = vfs_child_at(root, 0);
    assert(docs >= 0);
    int welcome = vfs_child_at(docs, 0);
    assert(welcome >= 0);

    char contents[ VFS_CONTENT_MAX ];
    size_t length = vfs_read_file(welcome, contents, sizeof(contents));
    assert(length > 0);
    assert(strstr(contents, "WELCOME TO EDITEK OS") != NULL);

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
    assert(!vfs_move(docs, folder)); /* reject directory cycles */

    int nested = vfs_create_directory(folder, "NESTED");
    int leaf = vfs_create_file(folder, "LEAF.TXT", "DIRECTORY COPY");
    int deep = vfs_create_file(nested, "DEEP.TXT", "NESTED CONTENT");
    assert(nested >= 0 && leaf >= 0 && deep >= 0);
    assert(vfs_copy_node(folder, root, "MOVE_COPY") >= 0);
    int copied_folder = vfs_find_path("/MOVE_COPY");
    int copied_nested = vfs_find_path("/MOVE_COPY/NESTED");
    int copied_leaf = vfs_find_path("/MOVE_COPY/LEAF.TXT");
    int copied_deep = vfs_find_path("/MOVE_COPY/NESTED/DEEP.TXT");
    assert(copied_folder >= 0 && copied_nested >= 0 &&
           copied_leaf >= 0 && copied_deep >= 0);
    char copied_text[VFS_CONTENT_MAX];
    assert(vfs_read_file(copied_leaf, copied_text, sizeof(copied_text)) == 14);
    assert(strcmp(copied_text, "DIRECTORY COPY") == 0);
    assert(vfs_read_file(copied_deep, copied_text, sizeof(copied_text)) == 14);
    assert(strcmp(copied_text, "NESTED CONTENT") == 0);
    assert(vfs_copy_node(folder, nested, "INVALID") == -1);

    assert(vfs_delete(copied_deep));
    assert(vfs_delete(copied_nested));
    assert(vfs_delete(copied_leaf));
    assert(vfs_delete(copied_folder));
    assert(vfs_delete(deep));
    assert(vfs_delete(nested));
    assert(vfs_delete(leaf));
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
