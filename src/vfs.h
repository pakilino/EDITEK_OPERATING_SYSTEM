#ifndef EDITEK_VFS_H
#define EDITEK_VFS_H

#include <stddef.h>
#include <stdint.h>
#include "blockdev.h"

#define VFS_NAME_MAX 24
#define VFS_CONTENT_MAX 160
#define VFS_MAX_NODES 64

typedef enum {
    VFS_UNUSED = 0,
    VFS_DIRECTORY = 1,
    VFS_FILE = 2
} vfs_type_t;

typedef struct {
    const char *name;
    const char *content; /* short preview for display; not a binary-safe API */
    int parent;
    vfs_type_t type;
    size_t size;
} vfs_node_t;

void vfs_init(void);
int vfs_attach_storage(block_device_t *device);
int vfs_storage_ready(void);
int vfs_root(void);
int vfs_find_path(const char *absolute_path);
int vfs_parent(int node);
size_t vfs_child_count(int directory);
int vfs_child_at(int directory, size_t index);
const vfs_node_t *vfs_get(int node);
int vfs_create_directory(int parent, const char *name);
int vfs_create_file(int parent, const char *name, const char *content);
int vfs_create_file_data(int parent, const char *name,
                         const void *data, size_t size);
int vfs_rename(int node, const char *name);
int vfs_write_file(int node, const char *content);
int vfs_write_file_data(int node, const void *data, size_t size);
size_t vfs_read_file(int node, char *buffer, size_t capacity);
int vfs_read_file_data(int node, uint64_t offset, void *buffer,
                       size_t length, size_t *bytes_read);
int vfs_move(int node, int new_parent);
int vfs_copy_file(int node, int new_parent, const char *new_name);
int vfs_copy_node(int node, int new_parent, const char *new_name);
int vfs_delete(int node);
/* Deletes a file or a complete directory subtree, leaves before parents. */
int vfs_delete_tree(int node);

#endif
