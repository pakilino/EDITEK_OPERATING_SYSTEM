#include "uefi_installer.h"

static void copy_entry(fat32_dirent_t *destination,
                       const fat32_dirent_t *source) {
    for (size_t i = 0; i <= FAT32_NAME_MAX; ++i)
        destination->name[i] = source->name[i];
    destination->attributes = source->attributes;
    destination->first_cluster = source->first_cluster;
    destination->size = source->size;
    destination->directory_sector = source->directory_sector;
    destination->directory_offset = source->directory_offset;
    destination->parent_cluster = source->parent_cluster;
}

static int ascii_name_equal(const char *left, const char *right) {
    if (!left || !right) return 0;
    while (*left && *right) {
        char a = *left++, b = *right++;
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return 0;
    }
    return *left == 0 && *right == 0;
}

/* Returns 1 when found, 0 when absent, and -1 on an enumeration error. */
static int find_entry(fat32_fs_t *fs, uint32_t directory_cluster,
                      const char *name, fat32_dirent_t *found) {
    size_t start_index = 0u;
    for (size_t page = 0; page < 4096u; ++page) {
        fat32_dirent_t entries[32];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(fs, directory_cluster, start_index,
                                       entries, 32u, &count, &has_more))
            return -1;
        for (size_t i = 0; i < count; ++i) {
            if (ascii_name_equal(entries[i].name, name)) {
                if (found) copy_entry(found, &entries[i]);
                return 1;
            }
        }
        if (!has_more) return 0;
        if (!count) return -1;
        start_index += count;
    }
    return -1;
}

static int ensure_directory(fat32_fs_t *fs,
                            const fat32_dirent_t *parent,
                            uint32_t parent_cluster,
                            const char *name,
                            fat32_dirent_t *directory,
                            int *created) {
    if (created) *created = 0;
    fat32_dirent_t existing;
    int found = find_entry(fs, parent_cluster, name, &existing);
    if (found < 0) return 0;
    if (found == 1) {
        if (!(existing.attributes & 0x10u) || (existing.attributes & 0x08u))
            return 0;
        copy_entry(directory, &existing);
        return 1;
    }
    if (!fat32_create_directory(fs, parent, name, directory)) return 0;
    if (created) *created = 1;
    return 1;
}

static void rollback_created_directories(
    fat32_fs_t *fs,
    const fat32_dirent_t *efi_directory, int efi_created,
    const fat32_dirent_t *editek_directory, int editek_created,
    const fat32_dirent_t *efi_boot_directory, int efi_boot_created,
    const fat32_dirent_t *boot_directory, int boot_created) {
    /* Remove only directories this transaction created, deepest first.
       FAT32 refuses removal unless the directory is still empty. */
    if (boot_created)
        (void)fat32_delete_empty_directory(fs, boot_directory);
    if (efi_boot_created)
        (void)fat32_delete_empty_directory(fs, efi_boot_directory);
    if (editek_created)
        (void)fat32_delete_empty_directory(fs, editek_directory);
    if (efi_created)
        (void)fat32_delete_empty_directory(fs, efi_directory);
}

static int verify_file(fat32_fs_t *fs, uint32_t directory_cluster,
                       const char *name, const void *expected,
                       size_t expected_size) {
    fat32_dirent_t file;
    if (find_entry(fs, directory_cluster, name, &file) != 1 ||
        (file.attributes & (0x01u | 0x08u | 0x10u)) ||
        file.size != expected_size)
        return 0;
    const uint8_t *bytes = (const uint8_t *)expected;
    uint8_t scratch[512];
    size_t offset = 0u;
    while (offset < expected_size) {
        size_t chunk = expected_size - offset;
        if (chunk > sizeof(scratch)) chunk = sizeof(scratch);
        if (!fat32_read_file(fs, &file, offset, scratch, chunk))
            return 0;
        for (size_t i = 0; i < chunk; ++i)
            if (scratch[i] != bytes[offset + i]) return 0;
        offset += chunk;
    }
    return 1;
}

static void rollback_file(fat32_fs_t *fs, uint32_t directory_cluster,
                          const char *name) {
    fat32_dirent_t file;
    if (find_entry(fs, directory_cluster, name, &file) == 1 &&
        !(file.attributes & (0x08u | 0x10u)))
        (void)fat32_delete_file(fs, &file);
}

static int create_write_verify(fat32_fs_t *fs,
                               const fat32_dirent_t *directory,
                               uint32_t directory_cluster,
                               const char *name, int use_lfn,
                               const void *data, size_t size) {
    fat32_dirent_t existing;
    if (find_entry(fs, directory_cluster, name, &existing) != 0)
        return 0;
    fat32_dirent_t created;
    int created_ok = use_lfn
        ? fat32_create_file_lfn13(fs, directory, name, &created)
        : fat32_create_file(fs, directory, name, &created);
    if (!created_ok) return 0;
    if (!fat32_write_file(fs, &created, data, size) ||
        !verify_file(fs, directory_cluster, name, data, size)) {
        rollback_file(fs, directory_cluster, name);
        return 0;
    }
    return 1;
}

static uint16_t installer_read_le16(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
}

static uint32_t installer_read_le32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static int valid_kernel_elf64_x86_64(const void *data, size_t size) {
    const uint8_t *bytes = (const uint8_t *)data;
    return bytes && size >= 64u &&
        bytes[0] == 0x7Fu && bytes[1] == 'E' &&
        bytes[2] == 'L' && bytes[3] == 'F' &&
        bytes[4] == 2u && bytes[5] == 1u && bytes[6] == 1u &&
        installer_read_le16(bytes + 18u) == 62u;
}

static int valid_uefi_pe32plus_x86_64(const void *data, size_t size) {
    const uint8_t *bytes = (const uint8_t *)data;
    if (!bytes || size < 64u || bytes[0] != 'M' || bytes[1] != 'Z')
        return 0;
    uint32_t pe_offset = installer_read_le32(bytes + 0x3Cu);
    if ((uint64_t)pe_offset + 24u > size ||
        bytes[pe_offset] != 'P' || bytes[pe_offset + 1u] != 'E' ||
        bytes[pe_offset + 2u] != 0u || bytes[pe_offset + 3u] != 0u ||
        installer_read_le16(bytes + pe_offset + 4u) != 0x8664u)
        return 0;

    uint16_t optional_size = installer_read_le16(bytes + pe_offset + 20u);
    uint64_t optional_offset = (uint64_t)pe_offset + 24u;
    if (optional_size < 70u ||
        optional_offset + optional_size > size ||
        installer_read_le16(bytes + optional_offset) != 0x020Bu)
        return 0;

    /* UEFI loads EFI applications (subsystem 10), not arbitrary PE images. */
    return installer_read_le16(bytes + optional_offset + 68u) == 10u;
}

static int installer_contains_text(const void *data, size_t size,
                                   const char *needle) {
    const uint8_t *bytes = (const uint8_t *)data;
    size_t length = 0u;
    while (needle[length]) ++length;
    if (!bytes || !length || length > size) return 0;
    for (size_t i = 0; i <= size - length; ++i) {
        size_t j = 0u;
        while (j < length && bytes[i + j] == (uint8_t)needle[j]) ++j;
        if (j == length) return 1;
    }
    return 0;
}

int editek_uefi_install(fat32_fs_t *fs, int is_efi_system_partition,
                        const editek_uefi_install_payload_t *payload) {
    if (!is_efi_system_partition || !fs || !fs->mounted || !fs->device ||
        !fs->device->write || !fs->device->flush || !payload ||
        !payload->kernel_data || !payload->kernel_size ||
        !payload->bootloader_data || !payload->bootloader_size ||
        !payload->config_data || !payload->config_size ||
        payload->kernel_size > 0xFFFFFFFFu ||
        payload->bootloader_size > 0xFFFFFFFFu ||
        payload->config_size > 0xFFFFFFFFu ||
        !valid_kernel_elf64_x86_64(payload->kernel_data, payload->kernel_size) ||
        !valid_uefi_pe32plus_x86_64(payload->bootloader_data,
                                   payload->bootloader_size) ||
        !installer_contains_text(payload->config_data, payload->config_size,
                                 "protocol: limine") ||
        !installer_contains_text(payload->config_data, payload->config_size,
                                 "path: boot():/boot/EDITEK-K.ELF") ||
        !installer_contains_text(payload->config_data, payload->config_size,
                                 "cmdline: editek.mode=live"))
        return 0;

    fat32_dirent_t efi_directory = {0}, editek_directory = {0};
    fat32_dirent_t boot_directory = {0}, efi_boot_directory = {0};
    fat32_dirent_t root_efi = {0}, root_boot = {0}, efi_boot_file = {0};
    int efi_created = 0, editek_created = 0;
    int efi_boot_created = 0, boot_created = 0;
    int efi_found = find_entry(fs, fs->root_cluster, "EFI", &root_efi);
    int boot_found = find_entry(fs, fs->root_cluster, "BOOT", &root_boot);
    if (efi_found < 0 || boot_found < 0) return 0;
    if (efi_found == 1 && !(root_efi.attributes & 0x10u)) return 0;
    if (boot_found == 1 && !(root_boot.attributes & 0x10u)) return 0;

    int editek_found = 0;
    if (efi_found == 1) {
        editek_found = find_entry(fs, root_efi.first_cluster,
                                  "EDITEK", &editek_directory);
        if (editek_found < 0 ||
            (editek_found == 1 && !(editek_directory.attributes & 0x10u)))
            return 0;
    }
    if (efi_found == 1 && editek_found == 1) {
        if (find_entry(fs, editek_directory.first_cluster,
                       "BOOTX64.EFI", NULL) != 0)
            return 0;
    }
    int efi_boot_found = 0;
    int fallback_found = 0;
    if (efi_found == 1) {
        efi_boot_found = find_entry(fs, root_efi.first_cluster,
                                    "BOOT", &efi_boot_directory);
        if (efi_boot_found < 0 ||
            (efi_boot_found == 1 &&
             !(efi_boot_directory.attributes & 0x10u)))
            return 0;
        if (efi_boot_found == 1) {
            fallback_found = find_entry(fs, efi_boot_directory.first_cluster,
                                        "BOOTX64.EFI", &efi_boot_file);
            if (fallback_found < 0 ||
                (fallback_found == 1 &&
                 (efi_boot_file.attributes & (0x08u | 0x10u))))
                return 0;
        }
    }
    if (boot_found == 1 &&
        find_entry(fs, root_boot.first_cluster, "EDITEK-K.ELF", NULL) != 0)
        return 0;
    if (find_entry(fs, fs->root_cluster, "limine.conf", NULL) != 0)
        return 0;

    uint64_t cluster_bytes =
        (uint64_t)fs->sectors_per_cluster * 512u;
    if (!cluster_bytes) return 0;
    uint64_t bootloader_clusters =
        ((uint64_t)payload->bootloader_size + cluster_bytes - 1u) / cluster_bytes;
    uint64_t required_clusters =
        ((uint64_t)payload->kernel_size + cluster_bytes - 1u) / cluster_bytes +
        bootloader_clusters +
        ((uint64_t)payload->config_size + cluster_bytes - 1u) / cluster_bytes;
    if (fallback_found == 0) required_clusters += bootloader_clusters;
    required_clusters += (efi_found == 0) + (editek_found == 0) +
                         (efi_boot_found == 0) + (boot_found == 0) + 3u;
    uint32_t free_clusters = 0u;
    if (!fat32_count_free_clusters(fs, &free_clusters) ||
        free_clusters < required_clusters)
        return 0;

    if (!ensure_directory(fs, NULL, fs->root_cluster, "EFI", &efi_directory,
                          &efi_created)) {
        rollback_created_directories(fs, &efi_directory, efi_created,
            &editek_directory, editek_created, &efi_boot_directory,
            efi_boot_created, &boot_directory, boot_created);
        return 0;
    }
    if (!ensure_directory(fs, &efi_directory, efi_directory.first_cluster,
                          "EDITEK", &editek_directory, &editek_created)) {
        rollback_created_directories(fs, &efi_directory, efi_created,
            &editek_directory, editek_created, &efi_boot_directory,
            efi_boot_created, &boot_directory, boot_created);
        return 0;
    }
    if (!ensure_directory(fs, &efi_directory, efi_directory.first_cluster,
                          "BOOT", &efi_boot_directory, &efi_boot_created)) {
        rollback_created_directories(fs, &efi_directory, efi_created,
            &editek_directory, editek_created, &efi_boot_directory,
            efi_boot_created, &boot_directory, boot_created);
        return 0;
    }
    if (!ensure_directory(fs, NULL, fs->root_cluster, "BOOT", &boot_directory,
                          &boot_created)) {
        rollback_created_directories(fs, &efi_directory, efi_created,
            &editek_directory, editek_created, &efi_boot_directory,
            efi_boot_created, &boot_directory, boot_created);
        return 0;
    }

    int bootloader_written = 0;
    int fallback_written = 0;
    int kernel_written = 0;
    if (!create_write_verify(fs, &editek_directory,
                             editek_directory.first_cluster,
                             "BOOTX64.EFI", 0,
                             payload->bootloader_data,
                             payload->bootloader_size)) {
        rollback_created_directories(fs, &efi_directory, efi_created,
            &editek_directory, editek_created, &efi_boot_directory,
            efi_boot_created, &boot_directory, boot_created);
        return 0;
    }
    bootloader_written = 1;

    /* Install the standard UEFI fallback path when it is unused. Never
       replace an existing EFI/BOOT/BOOTX64.EFI supplied by another OS. */
    if (!fallback_found) {
        if (!create_write_verify(fs, &efi_boot_directory,
                                 efi_boot_directory.first_cluster,
                                 "BOOTX64.EFI", 0,
                                 payload->bootloader_data,
                                 payload->bootloader_size)) {
            rollback_file(fs, editek_directory.first_cluster, "BOOTX64.EFI");
            rollback_created_directories(fs, &efi_directory, efi_created,
                &editek_directory, editek_created, &efi_boot_directory,
                efi_boot_created, &boot_directory, boot_created);
            return 0;
        }
        fallback_written = 1;
    }

    if (!create_write_verify(fs, &boot_directory,
                             boot_directory.first_cluster,
                             "EDITEK-K.ELF", 0,
                             payload->kernel_data, payload->kernel_size)) {
        if (fallback_written)
            rollback_file(fs, efi_boot_directory.first_cluster, "BOOTX64.EFI");
        rollback_file(fs, editek_directory.first_cluster, "BOOTX64.EFI");
        rollback_created_directories(fs, &efi_directory, efi_created,
            &editek_directory, editek_created, &efi_boot_directory,
            efi_boot_created, &boot_directory, boot_created);
        return 0;
    }
    kernel_written = 1;

    if (!create_write_verify(fs, NULL, fs->root_cluster, "limine.conf", 1,
                             payload->config_data, payload->config_size)) {
        if (kernel_written)
            rollback_file(fs, boot_directory.first_cluster, "EDITEK-K.ELF");
        if (fallback_written)
            rollback_file(fs, efi_boot_directory.first_cluster, "BOOTX64.EFI");
        if (bootloader_written)
            rollback_file(fs, editek_directory.first_cluster, "BOOTX64.EFI");
        rollback_created_directories(fs, &efi_directory, efi_created,
            &editek_directory, editek_created, &efi_boot_directory,
            efi_boot_created, &boot_directory, boot_created);
        return 0;
    }

    /* Verify the on-disk FAT and directory metadata through a fresh mount. */
    fat32_fs_t verification_fs;
    if (!blockdev_flush(fs->device) ||
        !fat32_mount(&verification_fs, fs->device) ||
        !verify_file(&verification_fs, editek_directory.first_cluster,
                     "BOOTX64.EFI", payload->bootloader_data,
                     payload->bootloader_size) ||
        (fallback_written &&
         !verify_file(&verification_fs, efi_boot_directory.first_cluster,
                      "BOOTX64.EFI", payload->bootloader_data,
                      payload->bootloader_size)) ||
        !verify_file(&verification_fs, boot_directory.first_cluster,
                     "EDITEK-K.ELF", payload->kernel_data,
                     payload->kernel_size) ||
        !verify_file(&verification_fs, fs->root_cluster,
                     "limine.conf", payload->config_data,
                     payload->config_size)) {
        rollback_file(fs, fs->root_cluster, "limine.conf");
        rollback_file(fs, boot_directory.first_cluster, "EDITEK-K.ELF");
        if (fallback_written)
            rollback_file(fs, efi_boot_directory.first_cluster, "BOOTX64.EFI");
        rollback_file(fs, editek_directory.first_cluster, "BOOTX64.EFI");
        rollback_created_directories(fs, &efi_directory, efi_created,
            &editek_directory, editek_created, &efi_boot_directory,
            efi_boot_created, &boot_directory, boot_created);
        return 0;
    }
    return 1;
}
