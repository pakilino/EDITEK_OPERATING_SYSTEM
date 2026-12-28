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
    const char *content;
    int parent;
    vfs_type_t type;
} vfs_node_t;

void vfs_init(void);
int vfs_attach_storage(block_device_t *device);
int vfs_root(void);
int vfs_find_path(const char *absolute_path);
size_t vfs_read_binary_file(int node, uint64_t offset,
                            void *buffer, size_t length);
size_t vfs_write_binary_file(int node, uint64_t offset,
                             const void *buffer, size_t length);
int vfs_file_size(int node, uint64_t *size);
int vfs_truncate_file(int node, uint64_t size);
int vfs_parent(int node);
size_t vfs_child_count(int directory);
int vfs_child_at(int directory, size_t index);
const vfs_node_t *vfs_get(int node);
int vfs_create_directory(int parent, const char *name);
int vfs_create_file(int parent, const char *name, const char *content);
int vfs_rename(int node, const char *name);
int vfs_write_file(int node, const char *content);
size_t vfs_read_file(int node, char *buffer, size_t capacity);
int vfs_move(int node, int new_parent);
int vfs_move_rename(int node, int new_parent, const char *new_name);
int vfs_copy_file(int node, int new_parent, const char *new_name);
int vfs_delete(int node);

#endif
