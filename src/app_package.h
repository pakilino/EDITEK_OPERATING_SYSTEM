#ifndef EDITEK_APP_PACKAGE_H
#define EDITEK_APP_PACKAGE_H

#include <stddef.h>
#include <stdint.h>
#include "fat32.h"
#include "process.h"

#define EDI_PACKAGE_MAGIC "EDITEKP1"
#define EDI_PACKAGE_VERSION 1u
#define EDI_PACKAGE_ARCH_X86_64 0x8664u
#define EDI_PACKAGE_APP_ID_MAX 24u
#define EDI_PACKAGE_DISPLAY_NAME_MAX 47u
#define EDI_PACKAGE_VERSION_TEXT_MAX 15u
#define EDI_PACKAGE_EXECUTABLE_NAME_MAX 24u
#define EDI_PACKAGE_MAX_EXECUTABLE_SIZE (64u * 1024u * 1024u)
#define EDI_PACKAGE_MAX_SIZE (EDI_PACKAGE_MAX_EXECUTABLE_SIZE + 4096u)
#define EDI_PACKAGE_MANIFEST_FILE "PACKAGE.MF"

typedef struct __attribute__((packed)) {
    uint8_t magic[8];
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
} editek_package_view_t;

typedef struct {
    const void *bytes;
    size_t size;
} editek_package_seed_entry_t;

typedef struct {
    int applications_directory;
    int application_directory;
    int executable_file;
    int manifest_file;
} editek_package_install_result_t;

_Static_assert(sizeof(editek_package_header_t) == 64u,
               "EDITEK package header ABI");
_Static_assert(sizeof(editek_package_manifest_t) == 136u,
               "EDITEK package manifest ABI");

uint64_t editek_package_checksum(const void *manifest, size_t manifest_size,
                                 const void *executable,
                                 size_t executable_size);
int editek_package_validate(const void *package, size_t package_size,
                            editek_package_view_t *view);
/* Installs a prevalidated batch onto an attached persistent EDITEKFS volume. */
int editek_package_install_seed(const editek_package_seed_entry_t *entries,
                                size_t entry_count);
int editek_package_install(const void *package, size_t package_size,
                           editek_package_install_result_t *result);
int editek_package_install_from_fat32(fat32_fs_t *filesystem,
                                      const fat32_dirent_t *file,
                                      editek_package_install_result_t *result);
int editek_package_uninstall(const char *app_id);
int editek_package_get_manifest(const char *app_id,
                                editek_package_manifest_t *manifest);
int editek_package_apply_manifest_capabilities(const char *app_id,
                                                editek_process_t *process);

#endif
