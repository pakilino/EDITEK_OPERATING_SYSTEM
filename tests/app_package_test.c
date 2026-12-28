#include "app_package.h"
#include "vfs.h"
#include "editekfs.h"
#include "elf_loader.h"
#include "executable_format.h"
#include "scheduler.h"
#include "syscall.h"
#include "paging.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_SECTORS 4096u
#define TEST_MEMORY_PAGES 64u
#define TEST_PHYSICAL_BASE 0x200000ULL
#define FAT_TEST_SECTORS 128u

static uint8_t disk[TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint8_t fat_disk[FAT_TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint8_t test_pages[TEST_MEMORY_PAGES][4096];
static uint8_t test_page_used[TEST_MEMORY_PAGES];


int scheduler_bind_thread_manager(editek_thread_manager_t *manager) {
    return manager && manager->initialized;
}
editek_thread_t *scheduler_create_thread(uint32_t pid, const char *name,
                                         editek_task_entry_t entry,
                                         void *argument) {
    (void)pid; (void)name; (void)entry; (void)argument;
    return 0;
}
int scheduler_enable_preemption(void) { return 0; }
__attribute__((noreturn))
void editek_enter_user_mode(uint64_t entry, uint64_t stack_top) {
    (void)entry; (void)stack_top;
    abort();
}

void boot_diag(const char *message) { (void)message; }
void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

static int disk_read(block_device_t *device, uint64_t lba,
                     uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= TEST_SECTORS ||
        count > TEST_SECTORS - lba) return 0;
    memcpy(buffer, &disk[lba][0], (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int disk_write(block_device_t *device, uint64_t lba,
                      uint32_t count, const void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= TEST_SECTORS ||
        count > TEST_SECTORS - lba) return 0;
    memcpy(&disk[lba][0], buffer, (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int disk_flush(block_device_t *device) { (void)device; return 1; }


static uint64_t test_alloc_page(void *context) {
    (void)context;
    for (size_t i = 0; i < TEST_MEMORY_PAGES; ++i) {
        if (!test_page_used[i]) {
            test_page_used[i] = 1;
            memset(test_pages[i], 0, sizeof(test_pages[i]));
            return TEST_PHYSICAL_BASE + i * VMM_PAGE_SIZE;
        }
    }
    return 0;
}
static void test_free_page(void *context, uint64_t physical) {
    (void)context;
    assert(physical >= TEST_PHYSICAL_BASE);
    uint64_t offset = physical - TEST_PHYSICAL_BASE;
    assert((offset & (VMM_PAGE_SIZE - 1u)) == 0);
    size_t index = (size_t)(offset / VMM_PAGE_SIZE);
    assert(index < TEST_MEMORY_PAGES && test_page_used[index]);
    test_page_used[index] = 0;
}
static void *test_phys_to_virt(void *context, uint64_t physical) {
    (void)context;
    if (physical < TEST_PHYSICAL_BASE) return 0;
    uint64_t offset = physical - TEST_PHYSICAL_BASE;
    if ((offset & (VMM_PAGE_SIZE - 1u)) != 0) return 0;
    size_t index = (size_t)(offset / VMM_PAGE_SIZE);
    return index < TEST_MEMORY_PAGES && test_page_used[index]
        ? test_pages[index] : 0;
}
static unsigned test_used_pages(void) {
    unsigned used = 0;
    for (size_t i = 0; i < TEST_MEMORY_PAGES; ++i)
        if (test_page_used[i]) ++used;
    return used;
}
static void test_load_installed_application(void) {
    memset(test_page_used, 0, sizeof(test_page_used));
    vmm_set_nx_enabled(1);
    uint64_t kernel_root = test_alloc_page(0);
    assert(kernel_root);
    vmm_space_t kernel_space;
    assert(vmm_space_init(&kernel_space, kernel_root, 0, test_alloc_page,
                          test_free_page, test_phys_to_virt, 0));
    editek_as_manager_t address_spaces;
    assert(editek_as_manager_init(&address_spaces, &kernel_space, 0, 0));
    editek_process_manager_t processes;
    assert(editek_process_manager_init(&processes, &address_spaces));

    editek_process_t *process = 0;
    editek_elf_loaded_image_t loaded;
    assert(editek_package_load("calculator", &processes, &process, &loaded));
    assert(process && process->state == EDI_PROCESS_CREATED);
    assert(process->capabilities == EDI_PROCESS_CAP_ALL);
    assert(strcmp(process->app_data_root,
                  "/USER/APPDATA/calculator") == 0);
    assert(loaded.entry == 0x400000u);
    assert(loaded.stack_top == 0x00007FFFFFFF0000ULL);

    uint64_t physical = 0, flags = 0;
    assert(editek_as_translate(&process->address_space, loaded.entry,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) && !(flags & VMM_PAGE_WRITABLE) &&
           !(flags & VMM_PAGE_NO_EXEC));
    assert(editek_as_translate(&process->address_space,
                               loaded.stack_top - 4u * VMM_PAGE_SIZE,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) && (flags & VMM_PAGE_WRITABLE) &&
           (flags & VMM_PAGE_NO_EXEC));

    uint32_t pid = process->pid;
    assert(editek_process_exit(process, 0));
    assert(editek_process_reap(&processes, pid));
    assert(test_used_pages() == 1u);
}


static int fat_disk_read(block_device_t *device, uint64_t lba,
                         uint32_t count, void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= FAT_TEST_SECTORS ||
        count > FAT_TEST_SECTORS - lba) return 0;
    memcpy(buffer, &fat_disk[lba][0],
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int fat_disk_write(block_device_t *device, uint64_t lba,
                          uint32_t count, const void *buffer) {
    (void)device;
    if (!buffer || !count || lba >= FAT_TEST_SECTORS ||
        count > FAT_TEST_SECTORS - lba) return 0;
    memcpy(&fat_disk[lba][0], buffer,
           (size_t)count * BLOCKDEV_SECTOR_SIZE);
    return 1;
}
static int fat_disk_flush(block_device_t *device) { (void)device; return 1; }
static void fat_put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
}
static void fat_put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16); p[3] = (uint8_t)(value >> 24);
}
static void make_fat32_package_source(const uint8_t *package,
                                      size_t package_size,
                                      block_device_t *source_device,
                                      fat32_fs_t *source_fs,
                                      fat32_dirent_t *package_file) {
    assert(package && package_size && package_size <= 9u * 512u);
    memset(fat_disk, 0, sizeof(fat_disk));
    uint8_t *boot = fat_disk[0];
    fat_put16(boot + 11, 512u);
    boot[13] = 1u;
    fat_put16(boot + 14, 1u);
    boot[16] = 1u;
    fat_put32(boot + 32, FAT_TEST_SECTORS);
    fat_put32(boot + 36, 1u);
    fat_put32(boot + 44, 2u);
    boot[510] = 0x55u; boot[511] = 0xAAu;

    fat_put32(&fat_disk[1][2u * 4u], 0x0FFFFFFFu);
    uint32_t clusters = (uint32_t)(package_size / 512u +
                                   (package_size % 512u != 0));
    for (uint32_t i = 0; i < clusters; ++i) {
        uint32_t current = 3u + i;
        uint32_t next = i + 1u == clusters ? 0x0FFFFFFFu : current + 1u;
        fat_put32(&fat_disk[1][current * 4u], next);
    }

    uint8_t *directory_entry = fat_disk[2];
    memcpy(directory_entry, "APP     EDP", 11u);
    directory_entry[11] = 0x20u;
    fat_put16(directory_entry + 20, 0u);
    fat_put16(directory_entry + 26, 3u);
    fat_put32(directory_entry + 28, (uint32_t)package_size);

    size_t copied = 0;
    for (uint32_t i = 0; i < clusters; ++i) {
        size_t chunk = package_size - copied;
        if (chunk > 512u) chunk = 512u;
        memcpy(fat_disk[3u + i], package + copied, chunk);
        copied += chunk;
    }

    *source_device = (block_device_t){
        "fat-package-source", FAT_TEST_SECTORS,
        fat_disk_read, fat_disk_write, fat_disk_flush, 0
    };
    assert(fat32_mount(source_fs, source_device));
    fat32_dirent_t entries[4];
    size_t count = 0;
    assert(fat32_list_root(source_fs, entries, 4u, &count));
    assert(count == 1u && strcmp(entries[0].name, "APP.EDP") == 0);
    *package_file = entries[0];
}

static uint64_t payload_hash(const uint8_t *manifest, size_t manifest_size,
                             const uint8_t *executable,
                             size_t executable_size) {
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0; i < manifest_size; ++i) {
        hash ^= manifest[i]; hash *= 1099511628211ULL;
    }
    for (size_t i = 0; i < executable_size; ++i) {
        hash ^= executable[i]; hash *= 1099511628211ULL;
    }
    return hash;
}

static void make_executable(uint8_t *image, size_t image_size) {
    const size_t payload_offset =
        (sizeof(editek_executable_header_t) +
         sizeof(editek_executable_segment_t) + 15u) & ~15u;
    assert(image_size == payload_offset + 16u);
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
        (editek_executable_segment_t *)(image +
            header->segment_table_offset);
    segment->virtual_address = 0x400000u;
    segment->file_offset = payload_offset;
    segment->file_size = 16u;
    segment->memory_size = 4096u;
    segment->flags = EDI_EXECUTABLE_FLAG_READ |
                     EDI_EXECUTABLE_FLAG_EXEC;
    segment->alignment = EDI_EXECUTABLE_PAGE_SIZE;
    for (unsigned i = 0; i < 16; ++i)
        image[payload_offset + i] = (uint8_t)(0x40u + i);
    header->checksum = editek_executable_checksum(image, image_size);
}

static uint8_t *make_package(size_t *package_size) {
    const size_t executable_size =
        ((sizeof(editek_executable_header_t) +
          sizeof(editek_executable_segment_t) + 15u) & ~15u) + 16u;
    const size_t manifest_offset = sizeof(editek_package_header_t);
    const size_t executable_offset =
        manifest_offset + sizeof(editek_package_manifest_t);
    *package_size = executable_offset + executable_size;
    uint8_t *package = calloc(1, *package_size);
    assert(package);

    editek_package_header_t *header =
        (editek_package_header_t *)package;
    memcpy(header->magic, "EDITEKP1", 8);
    header->version = EDI_PACKAGE_VERSION;
    header->architecture = EDI_PACKAGE_ARCH_X86_64;
    header->header_size = sizeof(*header);
    header->manifest_size = sizeof(editek_package_manifest_t);
    header->manifest_offset = manifest_offset;
    header->executable_offset = executable_offset;
    header->executable_size = executable_size;
    header->package_size = *package_size;

    editek_package_manifest_t *manifest =
        (editek_package_manifest_t *)(package + manifest_offset);
    strcpy(manifest->app_id, "calculator");
    strcpy(manifest->display_name, "EDITEK Calculator");
    strcpy(manifest->version, "1.0.0");
    strcpy(manifest->executable_name, "CALC.EDX");
    manifest->flags = EDI_PROCESS_CAP_ALL;

    uint8_t *executable = package + executable_offset;
    make_executable(executable, executable_size);
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest), executable,
                                    executable_size);
    return package;
}

static uint8_t *make_update_package(size_t *package_size, const char *version) {
    uint8_t *package = make_package(package_size);
    editek_package_header_t *header = (editek_package_header_t *)package;
    editek_package_manifest_t *manifest =
        (editek_package_manifest_t *)(package + header->manifest_offset);
    strcpy(manifest->version, version);
    uint8_t *executable = package + header->executable_offset;
    editek_executable_header_t *executable_header =
        (editek_executable_header_t *)executable;
    executable[executable_header->payload_offset] ^= 0x5Au;
    executable_header->checksum =
        editek_executable_checksum(executable,
                                   (size_t)header->executable_size);
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest), executable,
                                    (size_t)header->executable_size);
    return package;
}

int main(void) {
    block_device_t device = {
        "package-test", TEST_SECTORS, disk_read, disk_write, disk_flush, 0
    };
    memset(disk, 0, sizeof(disk));
    assert(editekfs_format(&device));

    editekfs_node_t root = {0};
    root.type = 1; root.parent = -1;
    strcpy(root.name, "EDITEK");
    assert(editekfs_write_node(0, &root));
    vfs_init();
    assert(vfs_attach_storage(&device));

    size_t package_size = 0;
    uint8_t *package = make_package(&package_size);
    editek_package_info_t info;
    assert(editek_package_validate(package, package_size, &info));
    assert(strcmp(info.manifest->app_id, "calculator") == 0);

    block_device_t source_device;
    fat32_fs_t source_fs = {0};
    fat32_dirent_t package_file;
    make_fat32_package_source(package, package_size, &source_device,
                             &source_fs, &package_file);
    fat32_dirent_t wrong_extension = package_file;
    strcpy(wrong_extension.name, "APP.TXT");
    assert(!editek_package_install_from_fat32(&source_fs,
                                               &wrong_extension, 0));

    editek_package_install_result_t installed;
    assert(editek_package_install_from_fat32(&source_fs, &package_file,
                                             &installed));
    assert(installed.applications_directory > 0);
    assert(installed.application_directory > 0);
    assert(installed.executable_node > 0);
    assert(installed.manifest_node > 0);
    assert(vfs_find_path("/APPLICATIONS/calculator") ==
           installed.application_directory);
    assert(vfs_find_path("/APPLICATIONS/calculator/CALC.EDX") ==
           installed.executable_node);
    editek_package_manifest_t installed_manifest;
    assert(editek_package_get_manifest("calculator", &installed_manifest));
    assert(strcmp(installed_manifest.display_name, "EDITEK Calculator") == 0);
    assert(strcmp(installed_manifest.version, "1.0.0") == 0);
    int app_data_directory = vfs_find_path("/USER/APPDATA/calculator");
    const vfs_node_t *app_data_entry = vfs_get(app_data_directory);
    assert(app_data_directory > 0 && app_data_entry &&
           app_data_entry->type == VFS_DIRECTORY);
    int app_data_file = vfs_create_file(app_data_directory, "NOTE.TXT", "");
    assert(app_data_file > 0);

    editekfs_node_t node;
    assert(editekfs_read_node((unsigned)installed.executable_node, &node));
    assert(node.type == 2 && node.file_size == info.executable_size);
    assert(strcmp(node.name, "CALC.EDX") == 0);
    uint8_t recovered[256];
    assert(info.executable_size <= sizeof(recovered));
    assert(editekfs_file_read((unsigned)installed.executable_node, 0,
                              recovered, info.executable_size));
    assert(memcmp(recovered, info.executable, info.executable_size) == 0);

    assert(editekfs_read_node((unsigned)installed.manifest_node, &node));
    assert(node.file_size == sizeof(editek_package_manifest_t));
    uint8_t manifest_copy[sizeof(editek_package_manifest_t)];
    assert(editekfs_file_read((unsigned)installed.manifest_node, 0,
                              manifest_copy, sizeof(manifest_copy)));
    assert(memcmp(manifest_copy, info.manifest, sizeof(manifest_copy)) == 0);

    /* Replace the installed executable/manifest without touching app data. */
    size_t update_size = 0u;
    uint8_t *update_package = make_update_package(&update_size, "1.1.0");
    editek_package_header_t *update_input_header =
        (editek_package_header_t *)update_package;
    editek_package_manifest_t *update_input_manifest =
        (editek_package_manifest_t *)(update_package +
                                      update_input_header->manifest_offset);
    assert(strcmp(update_input_manifest->version, "1.1.0") == 0);
    editek_package_install_result_t updated;
    assert(editek_package_update(update_package, update_size, &updated));
    assert(updated.application_directory == installed.application_directory);
    assert(updated.executable_node != installed.executable_node);
    assert(vfs_get(installed.executable_node) == 0);
    editekfs_node_t updated_manifest_metadata;
    assert(editekfs_read_node((unsigned)updated.manifest_node,
                              &updated_manifest_metadata));
    assert(updated_manifest_metadata.type == 2u);
    assert(updated_manifest_metadata.file_size ==
           sizeof(editek_package_manifest_t));
    editek_package_manifest_t updated_manifest_disk;
    assert(editekfs_file_read((unsigned)updated.manifest_node, 0,
                              &updated_manifest_disk,
                              sizeof(updated_manifest_disk)));
    printf("Package update manifest: input=[%s] stored=[%s] node=%d\\n",
           update_input_manifest->version, updated_manifest_disk.version,
           updated.manifest_node);
    assert(strcmp(updated_manifest_disk.version, "1.1.0") == 0);
    assert(editek_package_get_manifest("calculator", &installed_manifest));
    assert(strcmp(installed_manifest.version, "1.1.0") == 0);
    assert(vfs_find_path("/USER/APPDATA/calculator/NOTE.TXT") == app_data_file);
    assert(!editek_package_update(update_package, update_size, 0));
    assert(!editek_package_update(package, package_size, 0));
    size_t next_package_size = 0u;
    uint8_t *next_package = make_update_package(&next_package_size, "1.2.0");
    editek_package_header_t *update_header =
        (editek_package_header_t *)update_package;
    uint8_t update_bytes[256];
    assert(update_header->executable_size <= sizeof(update_bytes));
    assert(vfs_read_binary_file(updated.executable_node, 0, update_bytes,
                                (size_t)update_header->executable_size) ==
           update_header->executable_size);
    assert(memcmp(update_bytes,
                  update_package + update_header->executable_offset,
                  (size_t)update_header->executable_size) == 0);
    update_package[update_size - 1u] ^= 1u;
    assert(!editek_package_update(update_package, update_size, 0));
    update_package[update_size - 1u] ^= 1u;
    assert(editek_package_get_manifest("calculator", &installed_manifest));
    assert(strcmp(installed_manifest.version, "1.1.0") == 0);

    /* A staging-name collision must leave the installed version untouched. */
    int app_directory_for_conflict =
        vfs_find_path("/APPLICATIONS/calculator");
    int conflict = vfs_create_file(app_directory_for_conflict,
                                   ".EDITEK-OLD-EXE", "");
    assert(conflict > 0);
    assert(!editek_package_update(next_package, next_package_size, 0));
    assert(editek_package_get_manifest("calculator", &installed_manifest));
    assert(strcmp(installed_manifest.version, "1.1.0") == 0);
    assert(vfs_delete(conflict));

    /* The external package browser uses the same replacement path on FAT32. */
    block_device_t update_source_device;
    fat32_fs_t update_source_fs = {0};
    fat32_dirent_t update_file;
    make_fat32_package_source(next_package, next_package_size,
                             &update_source_device, &update_source_fs,
                             &update_file);
    assert(editek_package_update_from_fat32(&update_source_fs, &update_file,
                                            &updated));
    assert(editek_package_get_manifest("calculator", &installed_manifest));
    assert(strcmp(installed_manifest.version, "1.2.0") == 0);
    assert(vfs_find_path("/USER/APPDATA/calculator/NOTE.TXT") == app_data_file);

    assert(!editek_package_install(package, package_size, 0));
    test_load_installed_application();
    assert(vfs_attach_storage(&device));
    assert(editek_package_uninstall("calculator"));
    assert(!editek_package_uninstall("calculator"));
    assert(vfs_find_path("/APPLICATIONS/calculator") < 0);
    assert(vfs_find_path("/USER/APPDATA/calculator") == app_data_directory);
    assert(vfs_find_path("/USER/APPDATA/calculator/NOTE.TXT") == app_data_file);
    assert(editekfs_read_node((unsigned)installed.application_directory, &node));
    assert(node.type == 0);
    assert(editekfs_read_node((unsigned)installed.executable_node, &node));
    assert(node.type == 0);
    assert(editek_package_install(package, package_size, 0));
    assert(vfs_find_path("/USER/APPDATA/calculator/NOTE.TXT") == app_data_file);
    assert(editek_package_uninstall("calculator"));

    /* Reject checksum tampering, unsafe names, and non-x86-64 executables. */
    package[package_size - 1u] ^= 0x01u;
    assert(!editek_package_validate(package, package_size, &info));
    package[package_size - 1u] ^= 0x01u;
    package[0] ^= 0x01u;
    assert(!editek_package_validate(package, package_size, &info));
    package[0] ^= 0x01u;

    editek_package_header_t *header = (editek_package_header_t *)package;
    editek_package_manifest_t *manifest =
        (editek_package_manifest_t *)(package + header->manifest_offset);
    strcpy(manifest->app_id, "../escape");
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest),
                                    package + header->executable_offset,
                                    (size_t)header->executable_size);
    assert(!editek_package_validate(package, package_size, &info));

    strcpy(manifest->app_id, "calculator");
    strcpy(manifest->version, "1.2");
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest),
                                    package + header->executable_offset,
                                    (size_t)header->executable_size);
    assert(!editek_package_validate(package, package_size, &info));
    strcpy(manifest->version, "1.0.0");
    manifest->flags = 0x80000000u;
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest),
                                    package + header->executable_offset,
                                    (size_t)header->executable_size);
    assert(!editek_package_validate(package, package_size, &info));
    manifest->flags = EDI_PROCESS_CAP_ALL;
    uint8_t *executable = package + header->executable_offset;
    ((editek_executable_header_t *)executable)->architecture = 3;
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest), executable,
                                    (size_t)header->executable_size);
    assert(!editek_package_validate(package, package_size, &info));

    free(next_package);
    free(update_package);
    free(package);
    puts("EDITEK APPLICATION PACKAGE TEST: PASS");
    return 0;
}
