#ifndef EDITEK_UEFI_INSTALLER_H
#define EDITEK_UEFI_INSTALLER_H

#include <stddef.h>
#include <stdint.h>
#include "fat32.h"

typedef struct {
    const void *kernel_data;
    size_t kernel_size;
    const void *bootloader_data;
    size_t bootloader_size;
    const void *config_data;
    size_t config_size;
} editek_uefi_install_payload_t;

/* Copies EDITEK into a pre-existing FAT32 EFI System Partition.
 * Never formats the partition or replaces an existing target file.
 */
int editek_uefi_install(fat32_fs_t *fs, int is_efi_system_partition,
                        const editek_uefi_install_payload_t *payload);

#endif
