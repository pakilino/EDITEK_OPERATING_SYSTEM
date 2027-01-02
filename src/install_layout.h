#ifndef EDITEK_INSTALL_LAYOUT_H
#define EDITEK_INSTALL_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

/* Phase 2 layout planner. This module is deliberately read-only: it computes
   proposed GPT partition boundaries and never writes to a block device. */
#define EDITEK_INSTALL_SECTOR_SIZE 512u
#define EDITEK_INSTALL_GPT_ENTRY_COUNT 128u
#define EDITEK_INSTALL_GPT_ENTRY_SIZE 128u
#define EDITEK_INSTALL_GPT_ENTRY_SECTORS 32u
#define EDITEK_INSTALL_ALIGNMENT_SECTORS 2048u /* 1 MiB at 512 bytes/sector */
#define EDITEK_INSTALL_ESP_SECTORS 1048576u /* 512 MiB */
#define EDITEK_INSTALL_MIN_SYSTEM_SECTORS 131072u /* 64 MiB */

typedef struct {
    uint64_t disk_sector_count;
    uint64_t first_usable_lba;
    uint64_t last_usable_lba;
    uint64_t esp_start_lba;
    uint64_t esp_sector_count;
    uint64_t system_start_lba;
    uint64_t system_sector_count;
} editek_install_layout_t;

/* Returns 1 and fills layout for a supported 512-byte-sector disk.
   Returns 0 for too-small or invalid geometry. No disk I/O is performed. */
int editek_install_layout_plan(uint64_t disk_sector_count,
                               editek_install_layout_t *layout);

/* GPT on-disk byte order for the standard EFI System Partition type GUID. */
extern const uint8_t editek_install_esp_type_guid[16];

/* Project-reserved EDITEK system-volume GPT type GUID. */
extern const uint8_t editek_install_system_type_guid[16];


/* Read-only partition editor planning primitives. All extents are inclusive
   GPT LBAs represented as start + sector_count. They never write to disk. */
typedef struct {
    uint64_t start_lba;
    uint64_t sector_count;
} editek_partition_extent_t;

/* Validates an extent against GPT usable bounds and all occupied extents.
   Rejects zero-sized, overflowing, out-of-range, or overlapping layouts. */
int editek_partition_extent_valid(uint64_t first_usable_lba,
                                  uint64_t last_usable_lba,
                                  const editek_partition_extent_t *occupied,
                                  size_t occupied_count,
                                  uint64_t start_lba,
                                  uint64_t sector_count);

/* Finds the first aligned free extent of at least minimum_sectors. The
   returned extent consumes the remainder of that free gap, rounded down to
   alignment. Returns 0 without modifying outputs when no gap is suitable. */
int editek_partition_find_free_extent(uint64_t first_usable_lba,
                                      uint64_t last_usable_lba,
                                      const editek_partition_extent_t *occupied,
                                      size_t occupied_count,
                                      uint64_t minimum_sectors,
                                      uint64_t alignment_sectors,
                                      editek_partition_extent_t *result);

#endif
