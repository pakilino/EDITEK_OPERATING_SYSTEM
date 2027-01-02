#ifndef EDITEK_GPT_EDIT_H
#define EDITEK_GPT_EDIT_H
#include <stddef.h>
#include <stdint.h>
#include "blockdev.h"

/* Transactional GPT metadata operations. These alter partition metadata only;
   callers must format a newly-created partition separately. */
int editek_gpt_create_partition(block_device_t *disk,
                                const uint8_t type_guid[16],
                                const uint8_t unique_guid[16],
                                uint64_t start_lba, uint64_t sector_count,
                                const char *name);
int editek_gpt_delete_partition(block_device_t *disk, size_t partition_index);
#endif
