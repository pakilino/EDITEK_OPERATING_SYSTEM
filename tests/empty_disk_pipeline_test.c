#include "blockdev.h"
#include "partition.h"
#include "install_layout.h"
#include "install_gpt.h"
#include "install_filesystems.h"
#include "fat32.h"
#include "editekfs.h"
#include "vfs.h"
#include "uefi_installer.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_DISK_SECTORS 1181729u
#define MOCK_SECTOR_CAPACITY 4096u

typedef struct {
    uint64_t lba;
    uint8_t bytes[BLOCKDEV_SECTOR_SIZE];
} mock_sector_t;

typedef struct {
    mock_sector_t sectors[MOCK_SECTOR_CAPACITY];
    size_t count;
    unsigned flush_count;
} mock_disk_t;

void boot_diag(const char *message) { (void)message; }

static mock_sector_t *find_sector(mock_disk_t *disk, uint64_t lba,
                                  int create) {
    for (size_t i = 0; i < disk->count; ++i)
        if (disk->sectors[i].lba == lba) return &disk->sectors[i];
    if (!create || disk->count == MOCK_SECTOR_CAPACITY) return NULL;
    mock_sector_t *sector = &disk->sectors[disk->count++];
    sector->lba = lba;
    memset(sector->bytes, 0, sizeof(sector->bytes));
    return sector;
}

static int mock_read(block_device_t *device, uint64_t lba,
                     uint32_t count, void *buffer) {
    mock_disk_t *disk = device->context;
    uint8_t *out = buffer;
    if (!buffer || !count || lba >= device->sector_count ||
        count > device->sector_count - lba) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        mock_sector_t *sector = find_sector(disk, lba + i, 0);
        if (sector) memcpy(out + (size_t)i * BLOCKDEV_SECTOR_SIZE,
                           sector->bytes, BLOCKDEV_SECTOR_SIZE);
        else memset(out + (size_t)i * BLOCKDEV_SECTOR_SIZE, 0,
                    BLOCKDEV_SECTOR_SIZE);
    }
    return 1;
}

static int mock_write(block_device_t *device, uint64_t lba,
                      uint32_t count, const void *buffer) {
    mock_disk_t *disk = device->context;
    const uint8_t *in = buffer;
    if (!buffer || !count || lba >= device->sector_count ||
        count > device->sector_count - lba) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        mock_sector_t *sector = find_sector(disk, lba + i, 1);
        if (!sector) return 0;
        memcpy(sector->bytes, in + (size_t)i * BLOCKDEV_SECTOR_SIZE,
               BLOCKDEV_SECTOR_SIZE);
    }
    return 1;
}

static int mock_flush(block_device_t *device) {
    mock_disk_t *disk = device->context;
    ++disk->flush_count;
    return 1;
}

static int find_entry(fat32_fs_t *fs, uint32_t directory_cluster,
                      const char *name, fat32_dirent_t *out) {
    fat32_dirent_t entries[64];
    size_t count = 0;
    if (!fat32_list_directory(fs, directory_cluster, entries, 64u, &count))
        return 0;
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(entries[i].name, name) == 0) {
            if (out) *out = entries[i];
            return 1;
        }
    }
    return 0;
}

static void verify_file(fat32_fs_t *fs, uint32_t directory_cluster,
                        const char *name, const void *expected,
                        size_t expected_size) {
    fat32_dirent_t file;
    uint8_t bytes[256];
    assert(expected_size <= sizeof(bytes));
    assert(find_entry(fs, directory_cluster, name, &file));
    assert(file.size == expected_size);
    assert(fat32_read_file(fs, &file, 0u, bytes, expected_size));
    assert(memcmp(bytes, expected, expected_size) == 0);
}

int main(void) {
    static mock_disk_t disk_memory;
    block_device_t disk = {
        .name = "empty-disk-integration-mock",
        .sector_count = TEST_DISK_SECTORS,
        .read = mock_read,
        .write = mock_write,
        .flush = mock_flush,
        .context = &disk_memory
    };
    editek_install_layout_t layout;
    partition_blockdev_t esp_view, system_view;
    mbr_partition_t partitions[PARTITION_MAX_ENTRIES];
    uint8_t disk_guid[16], esp_guid[16], system_guid[16];

    memset(disk_guid, 0x11, sizeof(disk_guid));
    memset(esp_guid, 0x22, sizeof(esp_guid));
    memset(system_guid, 0x33, sizeof(system_guid));

    /* Same sequence as the empty-disk installer, on a sparse memory disk. */
    assert(editek_install_layout_plan(disk.sector_count, &layout));
    assert(editek_install_gpt_write(&disk, &layout, disk_guid,
                                    esp_guid, system_guid) == 1);

    size_t count = partition_scan(&disk, partitions, PARTITION_MAX_ENTRIES);
    assert(count == 2u);
    assert(partition_is_efi_system_partition(&partitions[0]));
    assert(partition_is_editek_system_volume(&partitions[1]));
    assert(partitions[0].start_lba == layout.esp_start_lba);
    assert(partitions[1].start_lba == layout.system_start_lba);

    assert(partition_view_init(&esp_view, &disk, layout.esp_start_lba,
                               layout.esp_sector_count));
    assert(partition_view_init(&system_view, &disk, layout.system_start_lba,
                               layout.system_sector_count));
    assert(editek_install_filesystems_prepare(&esp_view.device, &system_view.device,
                                               0x45444954u));

    fat32_fs_t esp_fs = {0};
    assert(fat32_mount(&esp_fs, &esp_view.device));
    assert(esp_fs.mounted);

    /* Minimal structurally valid fixtures exercise the real FAT32 UEFI
       installer without requiring the ISO's actual kernel/PE binaries. */
    uint8_t kernel_elf[64] = {0};
    kernel_elf[0] = 0x7Fu; kernel_elf[1] = 'E';
    kernel_elf[2] = 'L'; kernel_elf[3] = 'F';
    kernel_elf[4] = 2u; kernel_elf[5] = 1u; kernel_elf[6] = 1u;
    kernel_elf[18] = 0x3Eu;
    uint8_t uefi_pe[160] = {0};
    uefi_pe[0] = 'M'; uefi_pe[1] = 'Z';
    uefi_pe[0x3Cu] = 64u;
    uefi_pe[64] = 'P'; uefi_pe[65] = 'E';
    uefi_pe[68] = 0x64u; uefi_pe[69] = 0x86u;
    uefi_pe[84] = 72u;
    uefi_pe[88] = 0x0Bu; uefi_pe[89] = 0x02u;
    uefi_pe[156] = 10u;
    static const char installed_config[] =
        "timeout: 0\\ndefault_entry: 1\\n\\n/EDITEK OS\\n"
        "    protocol: limine\\n"
        "    path: boot():/boot/EDITEK-K.ELF\\n"
        "    cmdline: editek.mode=live\\n";
    editek_uefi_install_payload_t boot_payload = {
        .kernel_data = kernel_elf,
        .kernel_size = sizeof(kernel_elf),
        .bootloader_data = uefi_pe,
        .bootloader_size = sizeof(uefi_pe),
        .config_data = installed_config,
        .config_size = sizeof(installed_config) - 1u
    };
    assert(!editek_uefi_install(&esp_fs, 0, &boot_payload));
    assert(editek_uefi_install(&esp_fs, 1, &boot_payload));
    assert(fat32_mount(&esp_fs, &esp_view.device));
    fat32_dirent_t efi_dir, boot_dir, efi_boot_dir, editek_dir;
    assert(find_entry(&esp_fs, esp_fs.root_cluster, "EFI", &efi_dir));
    assert(find_entry(&esp_fs, esp_fs.root_cluster, "BOOT", &boot_dir));
    assert(find_entry(&esp_fs, efi_dir.first_cluster, "BOOT", &efi_boot_dir));
    assert(find_entry(&esp_fs, efi_dir.first_cluster, "EDITEK", &editek_dir));
    verify_file(&esp_fs, boot_dir.first_cluster, "EDITEK-K.ELF",
                kernel_elf, sizeof(kernel_elf));
    verify_file(&esp_fs, efi_boot_dir.first_cluster, "BOOTX64.EFI",
                uefi_pe, sizeof(uefi_pe));
    verify_file(&esp_fs, editek_dir.first_cluster, "BOOTX64.EFI",
                uefi_pe, sizeof(uefi_pe));
    verify_file(&esp_fs, esp_fs.root_cluster, "limine.conf",
                installed_config, sizeof(installed_config) - 1u);

    /* A fresh VFS mount must see the formatted, persistent EDITEK root. */
    vfs_init();
    assert(vfs_attach_storage(&system_view.device));
    assert(vfs_storage_ready());
    assert(vfs_find_path("/DOCUMENTS") >= 0);
    assert(vfs_find_path("/DOCUMENTS/WELCOME.TXT") >= 0);
    assert(vfs_find_path("/SYSTEM/README.TXT") >= 0);

    vfs_init();
    assert(vfs_attach_storage(&system_view.device));
    assert(vfs_find_path("/DOCUMENTS/WELCOME.TXT") >= 0);
    assert(vfs_find_path("/SYSTEM/README.TXT") >= 0);

    assert(disk_memory.flush_count >= 5u);
    puts("EDITEK EMPTY-DISK MEMORY INSTALL PIPELINE TEST: PASS");
    return 0;
}
