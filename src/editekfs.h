#ifndef EDITEK_EDITEKFS_H
#define EDITEK_EDITEKFS_H

#include <stddef.h>
#include <stdint.h>
#include "blockdev.h"

#define EDITEKFS_MAX_NODES 64u
#define EDITEKFS_NAME_MAX 24u
#define EDITEKFS_CONTENT_MAX 160u
#define EDITEKFS_VERSION 2u
#define EDITEKFS_DATA_CHECKSUM_MAGIC 0x45444331u

typedef struct {
    uint8_t type;
    int16_t parent;
    char name[EDITEKFS_NAME_MAX + 1u];
    char content[EDITEKFS_CONTENT_MAX]; /* inline bytes or short preview */
    uint64_t file_size;
    uint64_t data_lba;
    uint32_t data_sectors;
    uint32_t data_checksum;
    uint32_t data_checksum_magic;
} editekfs_node_t;

/* Formatting is destructive and must be requested explicitly by an installer. */
int editekfs_format(block_device_t *device);
/* Explicitly destructive install: formats only the supplied partition volume. */
int editekfs_install(block_device_t *device);
int editekfs_mount(block_device_t *device);
/* Header-only probes; migration performs full node-tree validation. */
int editekfs_is_v1(block_device_t *device);
int editekfs_is_v2(block_device_t *device);
/* Copy a validated v1 volume into a separate v2 destination; source is preserved. */
int editekfs_migrate_v1(block_device_t *source, block_device_t *destination);
int editekfs_read_node(unsigned node, editekfs_node_t *out);
int editekfs_write_node(unsigned node, const editekfs_node_t *value);
/* Binary-safe whole-file replacement and offset-based reads. */
int editekfs_write_file(unsigned node, const void *data, size_t size);
int editekfs_copy_file(unsigned source_node, unsigned destination_node);
int editekfs_read_file(unsigned node, uint64_t offset, void *buffer,
                       size_t length, size_t *bytes_read);
int editekfs_is_mounted(void);

#endif
