#ifndef EDITEK_INSTALL_FILESYSTEMS_H
#define EDITEK_INSTALL_FILESYSTEMS_H

#include <stdint.h>
#include "blockdev.h"

/* Destructively prepares the two new partitions described by the Phase 2
 * layout: FAT32 on the EFI System Partition and EDITEKFS on the system
 * partition. Caller must have confirmed the exact physical disk and both
 * partition ranges. The interactive installer calls this only after the
 * user confirms the selected physical disk for a complete installation.
 */
int editek_install_filesystems_prepare(block_device_t *esp_partition,
                                       block_device_t *system_partition,
                                       uint32_t esp_volume_id);

#endif
