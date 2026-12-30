#ifndef EDITEK_FAT32_H
#define EDITEK_FAT32_H

#include <stddef.h>
#include <stdint.h>
#include "blockdev.h"

#define FAT32_NAME_MAX 255u

typedef struct {
    char name[FAT32_NAME_MAX + 1u];
    uint8_t attributes;
    uint32_t first_cluster;
    uint32_t size;
    uint64_t directory_sector;
    uint16_t directory_offset;
} fat32_dirent_t;

typedef struct {
    block_device_t *device;
    uint32_t sectors_per_cluster;
    uint32_t reserved_sectors;
    uint32_t fat_count;
    uint32_t active_fat;
    uint32_t sectors_per_fat;
    uint32_t root_cluster;
    uint32_t total_sectors;
    uint32_t first_data_sector;
    uint32_t cluster_count;
    uint32_t max_cluster;
    int mounted;
} fat32_fs_t;

/* FAT32 access. ASCII long filenames and 8.3 aliases are supported. */
int fat32_mount(fat32_fs_t *fs, block_device_t *device);
int fat32_list_directory(fat32_fs_t *fs, uint32_t directory_cluster,
                         fat32_dirent_t *entries, size_t capacity,
                         size_t *count);
int fat32_list_root(fat32_fs_t *fs, fat32_dirent_t *entries,
                    size_t capacity, size_t *count);
int fat32_read_file(fat32_fs_t *fs, const fat32_dirent_t *file,
                    uint64_t offset, void *buffer, size_t length);
/* Rewrites an existing regular file without allocating or extending clusters. */
int fat32_write_file(fat32_fs_t *fs, const fat32_dirent_t *file,
                     const void *buffer, size_t length);

#endif
