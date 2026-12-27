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
    puts("EDITEK VFS tests: PASS");
    return 0;
}
