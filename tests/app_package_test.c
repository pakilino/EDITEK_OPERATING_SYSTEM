#include "app_package.h"
#include "editekfs.h"
#include "elf_loader.h"
#include "paging.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_SECTORS 4096u

typedef struct __attribute__((packed)) {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} test_elf_header_t;

typedef struct __attribute__((packed)) {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
} test_program_header_t;

static uint8_t disk[TEST_SECTORS][BLOCKDEV_SECTOR_SIZE];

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

static void make_elf(uint8_t *image, size_t image_size) {
    assert(image_size >= 4096u + 16u);
    memset(image, 0, image_size);
    test_elf_header_t *header = (test_elf_header_t *)image;
    test_program_header_t *program =
        (test_program_header_t *)(image + sizeof(*header));
    header->ident[0] = 0x7f; header->ident[1] = 'E';
    header->ident[2] = 'L'; header->ident[3] = 'F';
    header->ident[4] = 2; header->ident[5] = 1; header->ident[6] = 1;
    header->type = 2; header->machine = 62; header->version = 1;
    header->entry = 0x400000; header->phoff = sizeof(*header);
    header->ehsize = sizeof(*header); header->phentsize = sizeof(*program);
    header->phnum = 1;
    program->type = 1; program->flags = 5;
    program->offset = 4096; program->vaddr = 0x400000;
    program->filesz = 16; program->memsz = 4096; program->align = 4096;
    for (unsigned i = 0; i < 16; ++i) image[4096u + i] = (uint8_t)(0x40u + i);
}

static uint8_t *make_package(size_t *package_size) {
    const size_t executable_size = 4096u + 16u;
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

    uint8_t *executable = package + executable_offset;
    make_elf(executable, executable_size);
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest), executable,
                                    executable_size);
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

    size_t package_size = 0;
    uint8_t *package = make_package(&package_size);
    editek_package_info_t info;
    assert(editek_package_validate(package, package_size, &info));
    assert(strcmp(info.manifest->app_id, "calculator") == 0);

    editek_package_install_result_t installed;
    assert(editek_package_install(package, package_size, &installed));
    assert(installed.applications_directory > 0);
    assert(installed.application_directory > 0);
    assert(installed.executable_node > 0);
    assert(installed.manifest_node > 0);

    editekfs_node_t node;
    assert(editekfs_read_node((unsigned)installed.executable_node, &node));
    assert(node.type == 2 && node.file_size == 4112u);
    assert(strcmp(node.name, "CALC.EDX") == 0);
    uint8_t recovered[4112];
    assert(editekfs_file_read((unsigned)installed.executable_node, 0,
                              recovered, sizeof(recovered)));
    assert(memcmp(recovered,
                  package + sizeof(editek_package_header_t) +
                      sizeof(editek_package_manifest_t),
                  sizeof(recovered)) == 0);

    assert(editekfs_read_node((unsigned)installed.manifest_node, &node));
    assert(node.file_size == sizeof(editek_package_manifest_t));
    uint8_t manifest_copy[sizeof(editek_package_manifest_t)];
    assert(editekfs_file_read((unsigned)installed.manifest_node, 0,
                              manifest_copy, sizeof(manifest_copy)));
    assert(memcmp(manifest_copy, info.manifest, sizeof(manifest_copy)) == 0);

    assert(!editek_package_install(package, package_size, 0));
    assert(editekfs_mount(&device));
    assert(editek_package_uninstall("calculator"));
    assert(!editek_package_uninstall("calculator"));
    assert(editekfs_read_node((unsigned)installed.application_directory, &node));
    assert(node.type == 0);
    assert(editekfs_read_node((unsigned)installed.executable_node, &node));
    assert(node.type == 0);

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
    uint8_t *executable = package + header->executable_offset;
    ((test_elf_header_t *)executable)->machine = 3;
    header->checksum = payload_hash((const uint8_t *)manifest,
                                    sizeof(*manifest), executable,
                                    (size_t)header->executable_size);
    assert(!editek_package_validate(package, package_size, &info));

    free(package);
    puts("EDITEK APPLICATION PACKAGE TEST: PASS");
    return 0;
}
