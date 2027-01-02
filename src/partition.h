#ifndef EDITEK_PARTITION_H
#define EDITEK_PARTITION_H

#include <stddef.h>
#include <stdint.h>
#include "blockdev.h"

#define MBR_PRIMARY_PARTITIONS 4u
#define PARTITION_MAX_ENTRIES 128u

typedef struct {
    uint8_t type;
    uint64_t start_lba;
    uint64_t sector_count;
    uint8_t gpt_type_guid[16];
    uint8_t is_gpt;
    uint32_t gpt_entry_index; /* 1-based GPT slot; zero for MBR/EBR. */
} mbr_partition_t;

typedef struct {
    block_device_t device;
    block_device_t *parent;
    uint64_t start_lba;
    uint64_t sector_count;
    int read_only;
} partition_blockdev_t;

/* Detects GPT first, then falls back to validated MBR/EBR entries.
   Returns at most PARTITION_MAX_ENTRIES discovered partitions. */
size_t partition_scan(block_device_t *disk,
                      mbr_partition_t *partitions, size_t capacity);
/* True only for an MBR type 0xEF or the GPT EFI System Partition GUID. */
int partition_is_efi_system_partition(const mbr_partition_t *partition);
/* True only for the project-reserved EDITEK system-volume GPT type GUID. */
int partition_is_editek_system_volume(const mbr_partition_t *partition);

/* Reads validated primary MBR entries and bounded EBR logical partitions. */
size_t partition_scan_mbr(block_device_t *disk,
                          mbr_partition_t *partitions, size_t capacity);

/* Creates a bounded writable block-device view. */
int partition_view_init(partition_blockdev_t *view, block_device_t *parent,
                        uint64_t start_lba, uint64_t sector_count);
/* Creates a bounded read-only view, even when the parent has no write API. */
int partition_view_init_read_only(partition_blockdev_t *view,
                                  block_device_t *parent,
                                  uint64_t start_lba, uint64_t sector_count);

#endif
