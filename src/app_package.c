#include "app_package.h"
#include "process.h"
#include "elf_loader.h"
#include "heap.h"
#include "vfs.h"

/* Implemented by the kernel diagnostics console; tests provide a stub. */
extern void boot_diag(const char *message);

static void package_zero(void *memory, size_t size) {
    uint8_t *bytes = (uint8_t *)memory;
    for (size_t i = 0; i < size; ++i) bytes[i] = 0;
}

static int package_bytes_equal(const void *left, const void *right,
                               size_t size) {
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    for (size_t i = 0; i < size; ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}

static int package_strings_equal(const char *left, const char *right) {
    size_t i = 0;
    while (left[i] && right[i] && left[i] == right[i]) ++i;
    return left[i] == right[i];
}

static size_t bounded_length(const char *text, size_t capacity) {
    size_t length = 0;
    while (length < capacity && text[length]) ++length;
    return length;
}

static int safe_component(const char *text, size_t capacity,
                          size_t maximum, int allow_dots) {
    size_t length = bounded_length(text, capacity);
    if (!length || length > maximum || length == capacity ||
        (length == 1u && text[0] == '.') ||
        (length == 2u && text[0] == '.' && text[1] == '.'))
        return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' ||
              (allow_dots && c == '.')))
            return 0;
    }
    return 1;
}

static int valid_manifest(const editek_package_manifest_t *manifest) {
    if (!manifest || (manifest->flags & ~EDI_PROCESS_CAP_ALL) != 0 ||
        manifest->reserved != 0 ||
        !safe_component(manifest->app_id, sizeof(manifest->app_id),
                        EDI_PACKAGE_APP_ID_MAX, 1) ||
        !safe_component(manifest->version, sizeof(manifest->version),
                        EDI_PACKAGE_VERSION_TEXT_MAX, 1) ||
        !safe_component(manifest->executable_name,
                        sizeof(manifest->executable_name),
                        EDI_PACKAGE_EXECUTABLE_NAME_MAX, 1))
        return 0;
    size_t display_length =
        bounded_length(manifest->display_name, sizeof(manifest->display_name));
    if (!display_length ||
        display_length > EDI_PACKAGE_DISPLAY_NAME_MAX ||
        display_length == sizeof(manifest->display_name))
        return 0;
    for (size_t i = 0; i < display_length; ++i) {
        unsigned char c = (unsigned char)manifest->display_name[i];
        if (c < 32u || c > 126u) return 0;
    }
    const char *name = manifest->executable_name;
    size_t name_length =
        bounded_length(name, sizeof(manifest->executable_name));
    return name_length >= 5u &&
           name[name_length - 4u] == '.' &&
           name[name_length - 3u] == 'E' &&
           name[name_length - 2u] == 'D' &&
           name[name_length - 1u] == 'X';
}

static int range_valid(uint64_t offset, uint64_t length, size_t size) {
    return offset <= size && length <= (uint64_t)size - offset;
}

uint64_t editek_package_checksum(const void *manifest, size_t manifest_size,
                                 const void *executable,
                                 size_t executable_size) {
    if ((!manifest && manifest_size) || (!executable && executable_size))
        return 0;
    uint64_t hash = 14695981039346656037ULL;
    const uint8_t *parts[2] = {(const uint8_t *)manifest,
                               (const uint8_t *)executable};
    size_t lengths[2] = {manifest_size, executable_size};
    for (size_t part = 0; part < 2u; ++part) {
        for (size_t i = 0; i < lengths[part]; ++i) {
            hash ^= parts[part][i];
            hash *= 1099511628211ULL;
        }
    }
    return hash;
}

int editek_package_validate(const void *package, size_t package_size,
                            editek_package_view_t *view) {
    if (view) package_zero(view, sizeof(*view));
    if (!package || package_size < sizeof(editek_package_header_t) +
                                  sizeof(editek_package_manifest_t) +
                                  sizeof(editek_executable_header_t) ||
        package_size > EDI_PACKAGE_MAX_SIZE)
        return 0;
    const uint8_t *bytes = (const uint8_t *)package;
    const editek_package_header_t *header =
        (const editek_package_header_t *)bytes;
    if (!package_bytes_equal(header->magic, EDI_PACKAGE_MAGIC, 8) ||
        header->version != EDI_PACKAGE_VERSION ||
        header->architecture != EDI_PACKAGE_ARCH_X86_64 ||
        header->header_size != sizeof(*header) ||
        header->manifest_size != sizeof(editek_package_manifest_t) ||
        header->package_size != package_size ||
        header->manifest_offset != sizeof(*header) ||
        !header->executable_size ||
        header->executable_size > EDI_PACKAGE_MAX_EXECUTABLE_SIZE ||
        !range_valid(header->manifest_offset, header->manifest_size,
                     package_size) ||
        !range_valid(header->executable_offset, header->executable_size,
                     package_size) ||
        header->executable_offset !=
            header->manifest_offset + header->manifest_size ||
        header->executable_offset + header->executable_size != package_size)
        return 0;

    const editek_package_manifest_t *manifest =
        (const editek_package_manifest_t *)(bytes + header->manifest_offset);
    const uint8_t *executable = bytes + header->executable_offset;
    editek_elf_image_info_t executable_info;
    if (!package_bytes_equal(executable, EDI_EXECUTABLE_MAGIC, 8) ||
        !valid_manifest(manifest) ||
        header->checksum != editek_package_checksum(
            manifest, header->manifest_size,
            executable, (size_t)header->executable_size) ||
        !editek_executable_validate(executable,
            (size_t)header->executable_size, &executable_info))
        return 0;
    if (view) {
        view->manifest = manifest;
        view->executable = executable;
        view->executable_size = (size_t)header->executable_size;
    }
    return 1;
}

static int find_child(int directory, const char *name) {
    size_t count = vfs_child_count(directory);
    for (size_t i = 0; i < count; ++i) {
        int child = vfs_child_at(directory, i);
        const vfs_node_t *node = vfs_get(child);
        if (node && node->name && package_strings_equal(node->name, name))
            return child;
    }
    return -1;
}

static int ensure_applications_directory(int *created) {
    if (created) *created = 0;
    int root = vfs_root();
    int applications = find_child(root, "APPLICATIONS");
    if (applications >= 0) {
        const vfs_node_t *node = vfs_get(applications);
        return node && node->type == VFS_DIRECTORY ? applications : -1;
    }
    applications = vfs_create_directory(root, "APPLICATIONS");
    if (applications >= 0 && created) *created = 1;
    return applications;
}

int editek_package_install(const void *package, size_t package_size,
                           editek_package_install_result_t *result) {
    if (result) package_zero(result, sizeof(*result));
    editek_package_view_t view;
    if (!editek_package_validate(package, package_size, &view)) return 0;

    int applications_created = 0;
    int applications = ensure_applications_directory(&applications_created);
    if (applications < 0) return 0;
    if (find_child(applications, view.manifest->app_id) >= 0) {
        if (applications_created) (void)vfs_delete(applications);
        return 0;
    }

    int app_directory =
        vfs_create_directory(applications, view.manifest->app_id);
    if (app_directory < 0) {
        if (applications_created) (void)vfs_delete(applications);
        return 0;
    }
    int executable = vfs_create_file_data(app_directory,
        view.manifest->executable_name, view.executable,
        view.executable_size);
    if (executable < 0) {
        (void)vfs_delete(app_directory);
        if (applications_created) (void)vfs_delete(applications);
        return 0;
    }
    int manifest = vfs_create_file_data(app_directory,
        EDI_PACKAGE_MANIFEST_FILE, view.manifest,
        sizeof(*view.manifest));
    if (manifest < 0) {
        (void)vfs_delete(executable);
        (void)vfs_delete(app_directory);
        if (applications_created) (void)vfs_delete(applications);
        return 0;
    }
    if (result) {
        result->applications_directory = applications;
        result->application_directory = app_directory;
        result->executable_file = executable;
        result->manifest_file = manifest;
    }
    return 1;
}


int editek_package_install_seed(const editek_package_seed_entry_t *entries,
                                size_t entry_count) {
    if (!entries || !entry_count || entry_count > 16u ||
        !vfs_storage_ready())
        return 0;

    editek_package_view_t views[16];
    size_t required_nodes = 0;
    int applications = find_child(vfs_root(), "APPLICATIONS");
    if (applications < 0) ++required_nodes;
    else {
        const vfs_node_t *node = vfs_get(applications);
        if (!node || node->type != VFS_DIRECTORY) return 0;
    }

    /* Validate the entire batch and its capacity before the first disk write. */
    for (size_t i = 0; i < entry_count; ++i) {
        if (!entries[i].bytes || !entries[i].size ||
            !editek_package_validate(entries[i].bytes, entries[i].size,
                                     &views[i]) ||
            find_child(applications, views[i].manifest->app_id) >= 0)
            return 0;
        for (size_t j = 0; j < i; ++j) {
            if (package_strings_equal(views[i].manifest->app_id,
                                      views[j].manifest->app_id))
                return 0;
        }
        required_nodes += 3u;
    }

    size_t free_nodes = 0;
    for (int i = 0; i < (int)VFS_MAX_NODES; ++i)
        if (!vfs_get(i)) ++free_nodes;
    if (required_nodes > free_nodes) return 0;

    size_t installed = 0;
    for (; installed < entry_count; ++installed) {
        if (!editek_package_install(entries[installed].bytes,
                                    entries[installed].size, 0))
            break;
    }
    if (installed == entry_count) return 1;

    int rollback_ok = 1;
    while (installed > 0) {
        --installed;
        if (!editek_package_uninstall(views[installed].manifest->app_id))
            rollback_ok = 0;
    }
    if (!rollback_ok) {
        boot_diag("EDITEK PACKAGE SEED ERROR: ROLLBACK FAILED; SYSTEM VOLUME MAY CONTAIN PARTIAL APPLICATION SEED\r\n");
    }
    return 0;
}

int editek_package_uninstall(const char *app_id) {
    if (!app_id || !safe_component(app_id, EDI_PACKAGE_APP_ID_MAX + 1u,
                                   EDI_PACKAGE_APP_ID_MAX, 1))
        return 0;
    editek_package_manifest_t manifest;
    int applications = find_child(vfs_root(), "APPLICATIONS");
    const vfs_node_t *applications_entry = vfs_get(applications);
    if (applications < 0 || !applications_entry ||
        applications_entry->type != VFS_DIRECTORY)
        return 0;
    int app_directory = find_child(applications, app_id);
    const vfs_node_t *app_entry = vfs_get(app_directory);
    if (app_directory < 0 || !app_entry ||
        app_entry->type != VFS_DIRECTORY)
        return 0;

    int manifest_node = find_child(app_directory, EDI_PACKAGE_MANIFEST_FILE);
    size_t child_count = vfs_child_count(app_directory);
    if (manifest_node < 0) {
        /* Recover if a previous uninstall already removed both package files. */
        return child_count == 0u ? vfs_delete(app_directory) : 0;
    }
    if (!editek_package_get_manifest(app_id, &manifest)) return 0;
    int executable = find_child(app_directory, manifest.executable_name);
    const vfs_node_t *executable_entry = vfs_get(executable);
    const vfs_node_t *manifest_entry = vfs_get(manifest_node);
    if (!manifest_entry || manifest_entry->type != VFS_FILE ||
        (executable >= 0 &&
         (!executable_entry || executable_entry->type != VFS_FILE ||
          executable == manifest_node)) ||
        child_count != (executable >= 0 ? 2u : 1u))
        return 0;

    /* Allow a retry after the executable was removed but manifest removal failed. */
    if (executable >= 0 && !vfs_delete(executable)) return 0;
    if (!vfs_delete(manifest_node)) return 0;
    return vfs_delete(app_directory);
}

int editek_package_get_manifest(const char *app_id,
                                editek_package_manifest_t *manifest) {
    if (manifest) package_zero(manifest, sizeof(*manifest));
    if (!app_id || !manifest ||
        !safe_component(app_id, EDI_PACKAGE_APP_ID_MAX + 1u,
                        EDI_PACKAGE_APP_ID_MAX, 1))
        return 0;
    int applications = find_child(vfs_root(), "APPLICATIONS");
    const vfs_node_t *applications_entry = vfs_get(applications);
    if (applications < 0 || !applications_entry ||
        applications_entry->type != VFS_DIRECTORY)
        return 0;
    int app_directory = find_child(applications, app_id);
    const vfs_node_t *app_entry = vfs_get(app_directory);
    if (app_directory < 0 || !app_entry ||
        app_entry->type != VFS_DIRECTORY)
        return 0;
    int manifest_node = find_child(app_directory, EDI_PACKAGE_MANIFEST_FILE);
    const vfs_node_t *manifest_entry = vfs_get(manifest_node);
    if (manifest_node < 0 || !manifest_entry ||
        manifest_entry->type != VFS_FILE ||
        manifest_entry->size != sizeof(*manifest))
        return 0;
    size_t bytes_read = 0;
    if (!vfs_read_file_data(manifest_node, 0, manifest,
                            sizeof(*manifest), &bytes_read) ||
        bytes_read != sizeof(*manifest) || !valid_manifest(manifest))
        return 0;
    return package_strings_equal(manifest->app_id, app_id);
}

int editek_package_apply_manifest_capabilities(const char *app_id,
                                                editek_process_t *process) {
    if (!process) return 0;
    process->capabilities = 0;
    editek_package_manifest_t manifest;
    if (!editek_package_get_manifest(app_id, &manifest)) return 0;
    process->capabilities = manifest.flags;
    return 1;
}

int editek_package_install_from_fat32(fat32_fs_t *filesystem,
                                      const fat32_dirent_t *file,
                                      editek_package_install_result_t *result) {
    if (!filesystem || !filesystem->mounted || !file || !file->size ||
        file->size > EDI_PACKAGE_MAX_SIZE)
        return 0;
    uint8_t *package = (uint8_t *)kmalloc(file->size);
    if (!package) return 0;
    int read_ok = fat32_read_file(filesystem, file, 0,
                                  package, file->size);
    int installed = read_ok &&
        editek_package_install(package, file->size, result);
    kfree(package);
    return installed;
}
