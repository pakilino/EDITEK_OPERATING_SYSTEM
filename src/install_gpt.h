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
int editek_install_gpt_write(block_device_t *disk,
                             const editek_install_layout_t *layout,
                             const uint8_t disk_guid[16],
                             const uint8_t esp_unique_guid[16],
                             const uint8_t system_unique_guid[16]);

#endif
