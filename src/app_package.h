#ifndef EDITEK_APP_PACKAGE_H
#define EDITEK_APP_PACKAGE_H

#include <stddef.h>
#include <stdint.h>
#include "process.h"
#include "thread.h"
#include "elf_loader.h"
#include "fat32.h"

#define EDI_PACKAGE_VERSION 1u
#define EDI_PACKAGE_ARCH_X86_64 0x8664u
#define EDI_PACKAGE_APP_ID_MAX 24u
#define EDI_PACKAGE_DISPLAY_NAME_MAX 47u
#define EDI_PACKAGE_VERSION_TEXT_MAX 15u
#define EDI_PACKAGE_EXECUTABLE_NAME_MAX 24u
#define EDI_PACKAGE_MANIFEST_NAME "PACKAGE.MF"

typedef struct __attribute__((packed)) {
    uint8_t magic[8];             /* "EDITEKP1" */
    uint32_t version;
    uint32_t architecture;
    uint32_t header_size;
    uint32_t manifest_size;
    uint64_t manifest_offset;
    uint64_t executable_offset;
    uint64_t executable_size;
    uint64_t package_size;
    uint64_t checksum;
} editek_package_header_t;

typedef struct __attribute__((packed)) {
    char app_id[32];
    char display_name[48];
    char version[16];
    char executable_name[32];
    uint32_t flags;
    uint32_t reserved;
} editek_package_manifest_t;

typedef struct {
    const editek_package_manifest_t *manifest;
    const uint8_t *executable;
    size_t executable_size;
} editek_package_info_t;

typedef struct {
    int applications_directory;
    int application_directory;
    int executable_node;
    int manifest_node;
} editek_package_install_result_t;

/* Validates package layout, checksum, manifest fields and the x86-64 ELF payload. */
int editek_package_validate(const void *package, size_t package_size,
                            editek_package_info_t *out);
/* Installs an application into /APPLICATIONS without formatting the volume. */
int editek_package_install(const void *package, size_t package_size,
                           editek_package_install_result_t *out);
/* Replaces an installed app's executable and manifest while preserving app data. */
int editek_package_update(const void *package, size_t package_size,
                          editek_package_install_result_t *out);
int editek_package_install_from_fat32(fat32_fs_t *source,
                                      const fat32_dirent_t *file,
                                      editek_package_install_result_t *out);
int editek_package_update_from_fat32(fat32_fs_t *source,
                                      const fat32_dirent_t *file,
                                      editek_package_install_result_t *out);
/* Removes the application's files and directory from /APPLICATIONS. */
int editek_package_uninstall(const char *app_id);
int editek_package_get_manifest(const char *app_id,
                                editek_package_manifest_t *manifest_out);
/* Loads an installed executable into a new isolated process address space. */
int editek_package_start(const char *app_id,
                         editek_process_manager_t *processes,
                         editek_thread_manager_t *threads,
                         editek_process_t **process_out);
int editek_package_load(const char *app_id,
                        editek_process_manager_t *processes,
                        editek_process_t **process_out,
                        editek_elf_loaded_image_t *image_out);

#endif
