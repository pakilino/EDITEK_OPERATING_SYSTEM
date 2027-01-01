#ifndef EDITEK_FAT32_FORMAT_H
#define EDITEK_FAT32_FORMAT_H

#include <stdint.h>
#include "blockdev.h"

/* Formats a partition-relative 512-byte-sector block device as FAT32.
 * Destructive: caller must obtain explicit confirmation for this exact
 * partition. The formatter invalidates the old boot sector first and writes
 * the new boot sector last, so an interrupted format remains unmountable.
 * Requires flush support and verifies critical metadata by reading it back.
 */
int editek_fat32_format(block_device_t *partition, uint32_t volume_id);

#endif
