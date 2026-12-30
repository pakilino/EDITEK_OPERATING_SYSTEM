#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "vfs.h"

void boot_diag(const char *message) { (void)message; }

int main(void) {
    vfs_init();
    assert(!vfs_storage_ready());
    int root = vfs_root();
    assert(root == 0);
    assert(vfs_child_count(root) == 3);
    assert(vfs_find_path("/") == root);
    assert(vfs_find_path("/DOCUMENTS") == 1);
    assert(vfs_find_path("/DOCUMENTS/") == 1);
    assert(vfs_find_path("/DOCUMENTS/WELCOME.TXT") == 2);
    assert(vfs_find_path("/DOCUMENTS/WELCOME.TXT/") == -1);
    assert(vfs_find_path("/DOCUMENTS//") == -1);

    /* Path components must not contain separators or traversal names. */
    assert(vfs_create_file(root, ".", "invalid") == -1);
    assert(vfs_create_file(root, "..", "invalid") == -1);
    assert(vfs_create_file(root, "BAD/NAME", "invalid") == -1);
    assert(vfs_create_file(root, "BAD\\NAME", "invalid") == -1);
    assert(vfs_create_file(root, "\001BAD", "invalid") == -1);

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

    /* Recursive directory copy preserves nested folders and file contents. */
    int tree = vfs_create_directory(root, "TREE");
    assert(tree >= 0);
    int subfolder = vfs_create_directory(tree, "SUB");
    assert(subfolder >= 0);
    int nested_file = vfs_create_file(subfolder, "NESTED.TXT",
                                      "RECURSIVE COPY CONTENT");
    assert(nested_file >= 0);
    int tree_copy = vfs_copy_node(tree, root, "TREE_COPY");
    assert(tree_copy >= 0);
    assert(vfs_get(tree_copy)->type == VFS_DIRECTORY);
    int copied_subfolder = vfs_child_at(tree_copy, 0);
    assert(copied_subfolder >= 0);
    assert(vfs_get(copied_subfolder)->type == VFS_DIRECTORY);
    int copied_nested_file = vfs_child_at(copied_subfolder, 0);
    assert(copied_nested_file >= 0);
    memset(contents, 0, sizeof(contents));
    assert(vfs_read_file(copied_nested_file, contents, sizeof(contents)) == 22u);
    assert(strcmp(contents, "RECURSIVE COPY CONTENT") == 0);
    assert(vfs_copy_node(tree, subfolder, "INVALID_COPY") == -1);

    /* A partial tree copy must roll back when the node table is nearly full. */
    int fillers[VFS_MAX_NODES];
    size_t filler_count = 0u;
    for (;;) {
        size_t free_nodes = 0u;
        for (int i = 0; i < VFS_MAX_NODES; ++i)
            if (!vfs_get(i)) ++free_nodes;
        if (free_nodes <= 1u) break;
        char filler_name[VFS_NAME_MAX + 1];
        snprintf(filler_name, sizeof(filler_name), "ROLLBACK%zu", filler_count);
        int filler = vfs_create_file(root, filler_name, "x");
        if (filler < 0) break;
        fillers[filler_count++] = filler;
    }
    size_t root_children_before = vfs_child_count(root);
    assert(vfs_copy_node(tree, root, "TREE_FAIL") == -1);
    assert(vfs_child_count(root) == root_children_before);
    while (filler_count) assert(vfs_delete(fillers[--filler_count]));

    assert(vfs_delete(copied_nested_file));
    assert(vfs_delete(copied_subfolder));
    assert(vfs_delete(tree_copy));
    assert(vfs_delete(nested_file));
    assert(vfs_delete(subfolder));
    assert(vfs_delete(tree));

    /* Recursive deletion removes nested files before their directories. */
    int delete_root = vfs_create_directory(root, "DELETE_TREE");
    int delete_child = vfs_create_directory(delete_root, "CHILD");
    int delete_file = vfs_create_file(delete_child, "ITEM.TXT", "REMOVE ME");
    assert(delete_root >= 0 && delete_child >= 0 && delete_file >= 0);
    assert(!vfs_delete(delete_root));
    assert(vfs_delete_tree(delete_root));
    assert(vfs_get(delete_root) == NULL);
    assert(vfs_get(delete_child) == NULL);
    assert(vfs_get(delete_file) == NULL);
    assert(!vfs_delete_tree(root));

    puts("EDITEK VFS tests: PASS");
    return 0;
}
