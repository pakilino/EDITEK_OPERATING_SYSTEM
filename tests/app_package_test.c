#include "app_package.h"
#include "editekfs.h"
#include "process.h"
#include "app_data.h"
#include "elf_loader.h"
#include "executable_format.h"
#include "paging.h"
#include "vfs.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void boot_diag(const char *message) { (void)message; }
void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

static size_t make_executable(uint8_t *image, size_t capacity) {
    const size_t payload_offset = 112u;
    const size_t image_size = payload_offset + 16u;
    assert(capacity >= image_size);
    memset(image, 0, image_size);
    editek_executable_header_t *header =
        (editek_executable_header_t *)image;
    memcpy(header->magic, EDI_EXECUTABLE_MAGIC, 8);
    header->version = EDI_EXECUTABLE_VERSION;
    header->architecture = EDI_EXECUTABLE_ARCH_X86_64;
    header->header_size = sizeof(*header);
    header->segment_count = 1u;
    header->entry = 0x400000u;
    header->image_size = image_size;
    header->segment_table_offset = sizeof(*header);
    header->payload_offset = payload_offset;
    editek_executable_segment_t *segment =
        (editek_executable_segment_t *)(image + sizeof(*header));
    segment->virtual_address = 0x400000u;
    segment->file_offset = payload_offset;
    segment->file_size = 16u;
    segment->memory_size = VMM_PAGE_SIZE;
    segment->flags = EDI_EXECUTABLE_FLAG_READ | EDI_EXECUTABLE_FLAG_EXEC;
    segment->alignment = EDI_EXECUTABLE_PAGE_SIZE;
    for (unsigned i = 0; i < 16u; ++i)
        image[payload_offset + i] = (uint8_t)(0x40u + i);
    header->checksum = editek_executable_checksum(image, image_size);
    return image_size;
}

static size_t make_package(uint8_t *package, size_t capacity) {
    uint8_t executable[256];
    size_t executable_size = make_executable(executable, sizeof(executable));
    size_t manifest_offset = sizeof(editek_package_header_t);
    size_t executable_offset = manifest_offset +
                               sizeof(editek_package_manifest_t);
    size_t package_size = executable_offset + executable_size;
    assert(capacity >= package_size);
    memset(package, 0, package_size);
    editek_package_header_t *header =
        (editek_package_header_t *)package;
    memcpy(header->magic, EDI_PACKAGE_MAGIC, 8);
    header->version = EDI_PACKAGE_VERSION;
    header->architecture = EDI_PACKAGE_ARCH_X86_64;
    header->header_size = sizeof(*header);
    header->manifest_size = sizeof(editek_package_manifest_t);
    header->manifest_offset = manifest_offset;
    header->executable_offset = executable_offset;
    header->executable_size = executable_size;
    header->package_size = package_size;
    editek_package_manifest_t *manifest =
        (editek_package_manifest_t *)(package + manifest_offset);
    memcpy(manifest->app_id, "calculator", sizeof("calculator"));
    memcpy(manifest->display_name, "EDITEK Calculator",
           sizeof("EDITEK Calculator"));
    memcpy(manifest->version, "1.0.0", sizeof("1.0.0"));
    memcpy(manifest->executable_name, "CALCULATOR.EDX",
           sizeof("CALCULATOR.EDX"));
    manifest->flags = EDI_PROCESS_CAP_ALL;
    memcpy(package + executable_offset, executable, executable_size);
    header->checksum = editek_package_checksum(
        manifest, sizeof(*manifest), package + executable_offset,
        executable_size);
    return package_size;
}

static int find_named_child(int parent, const char *name) {
    for (size_t i = 0; i < vfs_child_count(parent); ++i) {
        int child = vfs_child_at(parent, i);
        const vfs_node_t *node = vfs_get(child);
        if (node && node->name && strcmp(node->name, name) == 0)
            return child;
    }
    return -1;
}

static void test_package_validation_and_rejection(void) {
    uint8_t package[512];
    size_t size = make_package(package, sizeof(package));
    editek_package_view_t view;
    assert(editek_package_validate(package, size, &view));
    assert(strcmp(view.manifest->app_id, "calculator") == 0);
    assert(view.executable_size == 128u);
    assert(view.manifest->flags == EDI_PROCESS_CAP_ALL);

    editek_package_header_t *header = (editek_package_header_t *)package;
    uint64_t original_checksum = header->checksum;
    header->checksum ^= 1u;
    assert(!editek_package_validate(package, size, &view));
    header->checksum = original_checksum;

    editek_package_manifest_t *manifest =
        (editek_package_manifest_t *)(package + header->manifest_offset);
    memcpy(manifest->app_id, "../escape", sizeof("../escape"));
    header->checksum = editek_package_checksum(
        manifest, sizeof(*manifest), package + header->executable_offset,
        (size_t)header->executable_size);
    assert(!editek_package_validate(package, size, &view));

    size = make_package(package, sizeof(package));
    header = (editek_package_header_t *)package;
    manifest = (editek_package_manifest_t *)(package + header->manifest_offset);
    manifest->flags = 0x80000000u;
    header->checksum = editek_package_checksum(
        manifest, sizeof(*manifest), package + header->executable_offset,
        (size_t)header->executable_size);
    assert(!editek_package_validate(package, size, &view));

    size = make_package(package, sizeof(package));
    header = (editek_package_header_t *)package;
    header->architecture = 3u;
    assert(!editek_package_validate(package, size, &view));
}

static void test_install_get_manifest_and_uninstall(void) {
    uint8_t package[512];
    size_t size = make_package(package, sizeof(package));
    editek_package_install_result_t installed;
    vfs_init();
    assert(editek_package_install(package, size, &installed));
    assert(installed.applications_directory >= 0);
    assert(installed.application_directory >= 0);
    assert(installed.executable_file >= 0);
    assert(installed.manifest_file >= 0);

    const vfs_node_t *executable = vfs_get(installed.executable_file);
    assert(executable && executable->type == VFS_FILE &&
           executable->size == 128u);
    uint8_t actual[128];
    size_t bytes_read = 0;
    assert(vfs_read_file_data(installed.executable_file, 0, actual,
                              sizeof(actual), &bytes_read));
    assert(bytes_read == sizeof(actual));
    assert(memcmp(actual, package + sizeof(editek_package_header_t) +
                  sizeof(editek_package_manifest_t), sizeof(actual)) == 0);

    editek_package_manifest_t manifest;
    assert(editek_package_get_manifest("calculator", &manifest));
    assert(strcmp(manifest.display_name, "EDITEK Calculator") == 0);
    assert(manifest.flags == EDI_PROCESS_CAP_ALL);

    /* A manifest with trailing data is not accepted as a valid install record. */
    editek_package_manifest_t saved_manifest = manifest;
    uint8_t oversized_manifest[sizeof(manifest) + 1u];
    memcpy(oversized_manifest, &saved_manifest, sizeof(saved_manifest));
    oversized_manifest[sizeof(manifest)] = 0u;
    assert(vfs_write_file_data(installed.manifest_file, oversized_manifest,
                               sizeof(oversized_manifest)));
    assert(!editek_package_get_manifest("calculator", &manifest));
    assert(vfs_write_file_data(installed.manifest_file, &saved_manifest,
                               sizeof(saved_manifest)));
    assert(editek_package_get_manifest("calculator", &manifest));

    editek_process_t launched_process = {0};
    assert(editek_package_apply_manifest_capabilities("calculator",
                                                       &launched_process));
    assert(launched_process.capabilities == EDI_PROCESS_CAP_ALL);
    static const char private_note[] = "keep app data after uninstall";
    assert(editek_app_file_write("calculator", "note.txt", private_note,
                                 sizeof(private_note) - 1u));
    assert(!editek_package_install(package, size, NULL));
    int extra = vfs_create_file_data(installed.application_directory,
                                     "CUSTOM.TXT", "keep", 4u);
    assert(extra >= 0);
    assert(!editek_package_uninstall("calculator"));
    assert(vfs_get(installed.executable_file) != NULL);
    assert(vfs_get(installed.manifest_file) != NULL);
    assert(vfs_delete(extra));
    /* Simulate a retry after the executable deletion already succeeded. */
    assert(vfs_delete(installed.executable_file));
    assert(editek_package_uninstall("calculator"));
    assert(!editek_package_get_manifest("calculator", &manifest));
    memset(&manifest, 0xA5, sizeof(manifest));
    assert(!editek_package_get_manifest("../invalid", &manifest));
    const uint8_t *manifest_bytes = (const uint8_t *)&manifest;
    for (size_t i = 0; i < sizeof(manifest); ++i)
        assert(manifest_bytes[i] == 0u);
    launched_process.capabilities = EDI_PROCESS_CAP_ALL;
    assert(!editek_package_apply_manifest_capabilities("calculator",
                                                        &launched_process));
    assert(launched_process.capabilities == 0);
    assert(!editek_package_uninstall("calculator"));
    char private_readback[64] = {0};
    size_t private_bytes = 0;
    assert(editek_app_file_read("calculator", "note.txt", private_readback,
                                sizeof(private_readback), &private_bytes));
    assert(private_bytes == sizeof(private_note) - 1u);
    assert(memcmp(private_readback, private_note, private_bytes) == 0);

    int applications = find_named_child(vfs_root(), "APPLICATIONS");
    assert(applications >= 0 && vfs_child_count(applications) == 0);

    /* A failed install rollback may leave an empty app directory without a
       manifest. Uninstall should safely remove that empty orphan, but not a
       directory containing unrelated files. */
    int orphan = vfs_create_directory(applications, "orphan");
    assert(orphan >= 0);
    assert(editek_package_uninstall("orphan"));
    assert(vfs_child_count(applications) == 0);

    int blocked = vfs_create_directory(applications, "blocked");
    assert(blocked >= 0);
    int unrelated = vfs_create_file_data(blocked, "KEEP.TXT", "keep", 4u);
    assert(unrelated >= 0);
    assert(!editek_package_uninstall("blocked"));
    assert(vfs_get(unrelated) != NULL);
    assert(vfs_delete(unrelated));
    assert(editek_package_uninstall("blocked"));
    assert(vfs_child_count(applications) == 0);
}


#define FAT_TEST_SECTORS 128u
static uint8_t fat_test_disk[FAT_TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];

#define STORAGE_TEST_SECTORS 256u
static uint8_t storage_test_disk[STORAGE_TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint64_t fail_storage_write_lba = UINT64_MAX;

static int storage_disk_read(block_device_t *device, uint64_t lba,
                             uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= STORAGE_TEST_SECTORS ||
        count > STORAGE_TEST_SECTORS - lba) return 0;
    memcpy(buffer, &storage_test_disk[lba][0],
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int storage_disk_write(block_device_t *device, uint64_t lba,
                              uint32_t count, const void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= STORAGE_TEST_SECTORS ||
        count > STORAGE_TEST_SECTORS - lba || lba == fail_storage_write_lba)
        return 0;
    memcpy(&storage_test_disk[lba][0], buffer,
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int storage_disk_flush(block_device_t *device) {
    (void)device; return 1;
}

static void fat_put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
}
static void fat_put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16); p[3] = (uint8_t)(value >> 24);
}
static int fat_disk_read(block_device_t *device, uint64_t lba,
                         uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= FAT_TEST_SECTORS ||
        count > FAT_TEST_SECTORS - lba) return 0;
    memcpy(buffer, &fat_test_disk[lba][0],
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int fat_disk_write(block_device_t *device, uint64_t lba,
                          uint32_t count, const void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= FAT_TEST_SECTORS ||
        count > FAT_TEST_SECTORS - lba) return 0;
    memcpy(&fat_test_disk[lba][0], buffer,
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int fat_disk_flush(block_device_t *device) {
    (void)device; return 1;
}
static void fat_make_volume(const uint8_t *package, size_t package_size) {
    assert(package_size <= BLOCKDEV_SECTOR_SIZE);
    memset(fat_test_disk, 0, sizeof(fat_test_disk));
    uint8_t *boot = fat_test_disk[0];
    fat_put16(boot + 11, 512u);
    boot[13] = 1u;
    fat_put16(boot + 14, 1u);
    boot[16] = 1u;
    fat_put32(boot + 32, FAT_TEST_SECTORS);
    fat_put32(boot + 36, 1u);
    fat_put32(boot + 44, 2u);
    boot[510] = 0x55u; boot[511] = 0xAAu;
    fat_put32(&fat_test_disk[1][2u * 4u], 0x0FFFFFFFu);
    fat_put32(&fat_test_disk[1][3u * 4u], 0x0FFFFFFFu);
    uint8_t *entry = fat_test_disk[2];
    memcpy(entry, "CALC    EDP", 11u);
    entry[11] = 0x20u;
    fat_put16(entry + 20, 0u);
    fat_put16(entry + 26, 3u);
    fat_put32(entry + 28, (uint32_t)package_size);
    memcpy(fat_test_disk[3], package, package_size);
}

static void test_install_from_fat32(void) {
    uint8_t package[512];
    size_t package_size = make_package(package, sizeof(package));
    fat_make_volume(package, package_size);
    block_device_t device = {
        "fat32-package-test", FAT_TEST_SECTORS,
        fat_disk_read, fat_disk_write, fat_disk_flush, NULL
    };
    fat32_fs_t filesystem = {0};
    assert(fat32_mount(&filesystem, &device));
    fat32_dirent_t entries[4];
    size_t count = 0;
    assert(fat32_list_root(&filesystem, entries, 4u, &count));
    assert(count == 1u && strcmp(entries[0].name, "CALC.EDP") == 0);

    vfs_init();
    editek_package_install_result_t installed;
    assert(editek_package_install_from_fat32(&filesystem, &entries[0],
                                              &installed));
    editek_package_manifest_t manifest;
    assert(editek_package_get_manifest("calculator", &manifest));
    assert(strcmp(manifest.version, "1.0.0") == 0);
}

static void test_fat32_install_persists_to_editekfs(void) {
    uint8_t package[512];
    size_t package_size = make_package(package, sizeof(package));
    fat_make_volume(package, package_size);
    memset(storage_test_disk, 0, sizeof(storage_test_disk));

    block_device_t internal = {
        "editekfs-package-target", STORAGE_TEST_SECTORS,
        storage_disk_read, storage_disk_write, storage_disk_flush, NULL
    };
    block_device_t external = {
        "fat32-package-source", FAT_TEST_SECTORS,
        fat_disk_read, fat_disk_write, fat_disk_flush, NULL
    };
    assert(editekfs_install(&internal));
    vfs_init();
    assert(vfs_attach_storage(&internal));

    fat32_fs_t filesystem = {0};
    assert(fat32_mount(&filesystem, &external));
    fat32_dirent_t entries[4];
    size_t count = 0;
    assert(fat32_list_root(&filesystem, entries, 4u, &count));
    assert(count == 1u);
    editek_package_install_result_t installed;

    /* Fail manifest-node creation and verify install rollback removes its tree. */
    fail_storage_write_lba = 2u + 10u;
    assert(!editek_package_install_from_fat32(&filesystem, &entries[0],
                                              &installed));
    fail_storage_write_lba = UINT64_MAX;
    assert(vfs_find_path("/APPLICATIONS") == -1);
    vfs_init();
    assert(vfs_attach_storage(&internal));
    assert(vfs_find_path("/APPLICATIONS") == -1);

    assert(editek_package_install_from_fat32(&filesystem, &entries[0],
                                              &installed));

    /* A fresh VFS mount must retain the installed app and executable bytes. */
    vfs_init();
    assert(vfs_attach_storage(&internal));
    editek_package_manifest_t manifest;
    assert(editek_package_get_manifest("calculator", &manifest));
    assert(strcmp(manifest.version, "1.0.0") == 0);
    int executable = vfs_find_path(
        "/APPLICATIONS/calculator/CALCULATOR.EDX");
    assert(executable >= 0);
    uint8_t actual[128];
    size_t bytes_read = 0;
    assert(vfs_read_file_data(executable, 0, actual, sizeof(actual),
                              &bytes_read));
    assert(bytes_read == sizeof(actual));
    const editek_package_header_t *header =
        (const editek_package_header_t *)package;
    assert(memcmp(actual, package + header->executable_offset,
                  sizeof(actual)) == 0);

    /* Fail the manifest-node write after the executable node is removed. */
    fail_storage_write_lba = 2u + 10u;
    assert(!editek_package_uninstall("calculator"));
    fail_storage_write_lba = UINT64_MAX;
    /* Retrying must finish the partially completed uninstall safely. */
    assert(editek_package_uninstall("calculator"));
    vfs_init();
    assert(vfs_attach_storage(&internal));
    assert(!editek_package_get_manifest("calculator", &manifest));
}


static void test_seed_batch_requires_persistent_storage_and_preflights(void) {
    uint8_t package[512];
    size_t package_size = make_package(package, sizeof(package));
    editek_package_seed_entry_t entry = {package, package_size};
    memset(storage_test_disk, 0, sizeof(storage_test_disk));
    block_device_t internal = {
        "editekfs-seed-test", STORAGE_TEST_SECTORS,
        storage_disk_read, storage_disk_write, storage_disk_flush, NULL
    };
    assert(editekfs_install(&internal));
    vfs_init();
    assert(!editek_package_install_seed(&entry, 1u));
    assert(vfs_attach_storage(&internal));

    editek_package_seed_entry_t duplicate[2] = {entry, entry};
    assert(!editek_package_install_seed(duplicate, 2u));
    assert(vfs_find_path("/APPLICATIONS") == -1);

    assert(editek_package_install_seed(&entry, 1u));
    vfs_init();
    assert(vfs_attach_storage(&internal));
    editek_package_manifest_t manifest;
    assert(editek_package_get_manifest("calculator", &manifest));
    assert(vfs_find_path("/APPLICATIONS/calculator/CALCULATOR.EDX") >= 0);
}

int main(void) {
    test_package_validation_and_rejection();
    test_install_get_manifest_and_uninstall();
    test_install_from_fat32();
    test_fat32_install_persists_to_editekfs();
    test_seed_batch_requires_persistent_storage_and_preflights();
    return 0;
}
