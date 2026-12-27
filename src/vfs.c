#include "vfs.h"

/*
 * First EDITEK RAM filesystem.
 * Static storage keeps this early milestone independent of a heap allocator.
 * Contents are volatile and are reset on every reboot.
 */
static vfs_node_t nodes[VFS_MAX_NODES];
static size_t node_count;

void vfs_init(void) {
    static const vfs_node_t initial[] = {
        {"EDITEK", 0, -1, VFS_DIRECTORY},
        {"DOCUMENTS", 0, 0, VFS_DIRECTORY},
        {"WELCOME.TXT", "WELCOME TO EDITEK OS. THIS IS A SAMPLE FILE IN THE RAM FILESYSTEM.", 1, VFS_FILE},
        {"SYSTEM", 0, 0, VFS_DIRECTORY},
        {"README.TXT", "EDITEK OS IS AN INDEPENDENT X86-64 OPERATING SYSTEM PROJECT.", 3, VFS_FILE},
        {"PICTURES", 0, 0, VFS_DIRECTORY},
        {"SAMPLE.TXT", "THE FILE MANAGER CAN BROWSE RAM FILESYSTEM CONTENTS.", 5, VFS_FILE}
    };
    node_count = sizeof(initial) / sizeof(initial[0]);
    for (size_t i = 0; i < node_count; ++i) nodes[i] = initial[i];
}

int vfs_root(void) { return 0; }

int vfs_parent(int node) {
    if (node < 0 || (size_t)node >= node_count) return -1;
    return nodes[node].parent;
}

size_t vfs_child_count(int directory) {
    size_t count = 0;
    if (directory < 0 || (size_t)directory >= node_count ||
        nodes[directory].type != VFS_DIRECTORY) return 0;
    for (size_t i = 0; i < node_count; ++i)
        if (nodes[i].parent == directory) ++count;
    return count;
}

int vfs_child_at(int directory, size_t index) {
    if (directory < 0 || (size_t)directory >= node_count ||
        nodes[directory].type != VFS_DIRECTORY) return -1;
    for (size_t i = 0; i < node_count; ++i) {
        if (nodes[i].parent == directory) {
            if (index == 0) return (int)i;
            --index;
        }
    }
    return -1;
}

const vfs_node_t *vfs_get(int node) {
    if (node < 0 || (size_t)node >= node_count) return 0;
    return &nodes[node];
}
