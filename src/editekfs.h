#ifndef EDITEK_EDITEKFS_H
#define EDITEK_EDITEKFS_H

#include <stddef.h>
#include <stdint.h>
#include "blockdev.h"

#define EDITEKFS_MAX_NODES 64u
#define EDITEKFS_NAME_MAX 24u
#define EDITEKFS_CONTENT_MAX 160u
#define EDITEKFS_MAX_FILE_SIZE (64u * 1024u * 1024u)

typedef struct {
    uint8_t type;
    int16_t parent;
    char name[EDITEKFS_NAME_MAX + 1u];
    char content[EDITEKFS_CONTENT_MAX];
    uint64_t file_size;
    uint64_t data_lba;
    uint32_t data_sectors;
} editekfs_node_t;

/* Formatting is destructive and must be requested explicitly by an installer. */
int editekfs_format(block_device_t *device);
/* Explicitly destructive install: formats only the supplied partition volume. */
int editekfs_install(block_device_t *device);
int editekfs_mount(block_device_t *device);
int editekfs_read_node(unsigned node, editekfs_node_t *out);
int editekfs_write_node(unsigned node, const editekfs_node_t *value);
/* Replace/read complete file contents, including binary data and large files. */
int editekfs_file_write(unsigned node, const void *buffer, size_t length);
int editekfs_file_read(unsigned node, uint64_t offset, void *buffer, size_t length);
int editekfs_is_mounted(void);
block_device_t *editekfs_get_device(void);

#endif
