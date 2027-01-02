#ifndef EDITEK_INSTALL_GPT_H
#define EDITEK_INSTALL_GPT_H

#include <stdint.h>
#include "blockdev.h"
#include "install_layout.h"

/* Writes GPT metadata only. It does not format partitions or copy files.
   GUID arguments are 16-byte GPT on-disk byte sequences and must be nonzero
   and unique. On a reported write/flush/readback failure it restores and
   verifies the previous MBR and GPT metadata. Returns -1 if rollback cannot
   be verified; callers must stop before formatting or payload writes. */
/* Safely edits an existing, validated 128-entry GPT without replacing unrelated
   entries. slot is a 1-based GPT entry number. Create/delete update both GPT
   copies transactionally and never format partition contents. Returns 1 on
   success, 0 when rejected before writes, or -1 if rollback cannot be verified. */
/* Finds a free, aligned GPT extent using both CRC-validated GPT copies.
   This is read-only and rejects malformed/overlapping existing entries. */
int editek_gpt_find_free_extent(block_device_t *disk,
                                uint64_t minimum_sectors,
                                uint64_t alignment_sectors,
                                editek_partition_extent_t *result);

int editek_gpt_create_partition(block_device_t *disk,
                                const uint8_t type_guid[16],
                                const uint8_t unique_guid[16],
                                uint64_t start_lba, uint64_t sector_count,
                                const char *name, uint32_t *slot);
int editek_gpt_delete_partition(block_device_t *disk, uint32_t slot);

int editek_install_gpt_write(block_device_t *disk,
                             const editek_install_layout_t *layout,
                             const uint8_t disk_guid[16],
                             const uint8_t esp_unique_guid[16],
                             const uint8_t system_unique_guid[16]);

#endif
