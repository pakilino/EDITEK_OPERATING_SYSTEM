#ifndef EDITEK_VFS_H
#define EDITEK_VFS_H

#include <stddef.h>

#define VFS_NAME_MAX 24
#define VFS_MAX_NODES 16

typedef enum {
    VFS_DIRECTORY = 1,
    VFS_FILE = 2
} vfs_type_t;

typedef struct {
    const char *name;
    const char *content;
    int parent;
    vfs_type_t type;
} vfs_node_t;

void vfs_init(void);
int vfs_root(void);
int vfs_parent(int node);
size_t vfs_child_count(int directory);
int vfs_child_at(int directory, size_t index);
const vfs_node_t *vfs_get(int node);

#endif
