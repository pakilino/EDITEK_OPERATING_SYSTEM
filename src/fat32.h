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
    uint32_t parent_cluster;
} fat32_dirent_t;

typedef struct {
    block_device_t *device;
    uint32_t sectors_per_cluster;
    uint32_t reserved_sectors;
    uint32_t fat_count;
    uint32_t active_fat;
    uint32_t next_free_hint;
    int fat_mirroring_enabled;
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
int fat32_list_directory_page(fat32_fs_t *fs, uint32_t directory_cluster,
                              size_t start_index, fat32_dirent_t *entries,
                              size_t capacity, size_t *count, int *has_more);
int fat32_list_root(fat32_fs_t *fs, fat32_dirent_t *entries,
                    size_t capacity, size_t *count);
int fat32_read_file(fat32_fs_t *fs, const fat32_dirent_t *file,
                    uint64_t offset, void *buffer, size_t length);
/* Writes a regular file, allocating and linking extra clusters as needed. */
int fat32_write_file(fat32_fs_t *fs, const fat32_dirent_t *file,
                     const void *buffer, size_t length);
/* Deletes only a regular writable file and releases its cluster chain. */
int fat32_delete_file(fat32_fs_t *fs, const fat32_dirent_t *file);
/* Copies a regular file between FAT32 volumes, allocating a fresh destination chain. */
int fat32_copy_file(fat32_fs_t *source_fs, const fat32_dirent_t *source,
                    fat32_fs_t *destination_fs,
                    const fat32_dirent_t *destination_directory,
                    const char *destination_name, fat32_dirent_t *created);
/* Recursive directory copy and delete are depth-limited to eight levels. */
int fat32_copy_directory(fat32_fs_t *source_fs,
                         const fat32_dirent_t *source_directory,
                         fat32_fs_t *destination_fs,
                         const fat32_dirent_t *destination_parent,
                         const char *destination_name, fat32_dirent_t *created);
int fat32_delete_directory_recursive(fat32_fs_t *fs,
                                     const fat32_dirent_t *directory);
/* Deletes an empty writable directory; non-empty and root directories are refused. */
int fat32_delete_empty_directory(fat32_fs_t *fs,
                                 const fat32_dirent_t *directory);
/* Renames 8.3 entries or updates an existing LFN in place when the new name fits its current slots. */
int fat32_rename_entry(fat32_fs_t *fs, uint32_t parent_cluster,
                       const fat32_dirent_t *entry, const char *new_name);
/* Creates an empty regular 8.3 file; full directories grow by one cluster.
 * Existing names are never replaced.
 */
int fat32_create_file(fat32_fs_t *fs, const fat32_dirent_t *directory,
                      const char *name, fat32_dirent_t *created);
/* Creates an ASCII long-filename file (1-255 chars; up to 20 LFN slots). */
int fat32_create_file_lfn13(fat32_fs_t *fs,
                            const fat32_dirent_t *directory,
                            const char *name, fat32_dirent_t *created);
int fat32_create_directory(fat32_fs_t *fs,
                           const fat32_dirent_t *parent,
                           const char *name, fat32_dirent_t *created);
/* Counts free data clusters using the active FAT. */
int fat32_count_free_clusters(fat32_fs_t *fs, uint32_t *free_count);
/* Allocates and zeroes one cluster; caller must link it into a chain. */
int fat32_allocate_cluster(fat32_fs_t *fs, uint32_t *cluster_out);

#endif
