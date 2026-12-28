#include "app_package.h"
#include "editekfs.h"
#include "elf_loader.h"
#include "heap.h"
#include "scheduler.h"
#include "syscall.h"
#include "vfs.h"
#include <stddef.h>
#include <stdint.h>

#define PACKAGE_MAGIC "EDITEKP1"

_Static_assert(sizeof(editek_package_header_t) == 64u,
               "EDITEK package header layout changed");
_Static_assert(sizeof(editek_package_manifest_t) == 136u,
               "EDITEK package manifest layout changed");

static int bytes_match(const uint8_t *a, const char *b, size_t length) {
    for (size_t i = 0; i < length; ++i)
        if (a[i] != (uint8_t)b[i]) return 0;
    return 1;
}

static size_t bounded_length(const char *text, size_t capacity) {
    for (size_t i = 0; i < capacity; ++i)
        if (!text[i]) return i;
    return capacity;
}

static int range_valid(uint64_t offset, uint64_t length, size_t total) {
    return offset <= total && length <= (uint64_t)total - offset;
}

static uint64_t hash_package_payload(const uint8_t *manifest,
                                     size_t manifest_size,
                                     const uint8_t *executable,
                                     size_t executable_size) {
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0; i < manifest_size; ++i) {
        hash ^= manifest[i];
        hash *= 1099511628211ULL;
    }
    for (size_t i = 0; i < executable_size; ++i) {
        hash ^= executable[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static int valid_component(const char *text, size_t capacity,
                           size_t maximum, int allow_dot) {
    size_t length = bounded_length(text, capacity);
    if (!length || length > maximum) return 0;
    if ((length == 1 && text[0] == '.') ||
        (length == 2 && text[0] == '.' && text[1] == '.'))
        return 0;
    for (size_t i = 0; i < length; ++i) {
        char c = text[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' ||
              (allow_dot && c == '.')))
            return 0;
    }
    return 1;
}

static int valid_display_text(const char *text, size_t capacity,
                              size_t maximum) {
    size_t length = bounded_length(text, capacity);
    if (!length || length > maximum) return 0;
    for (size_t i = 0; i < length; ++i)
        if ((uint8_t)text[i] < 32u || (uint8_t)text[i] > 126u) return 0;
    return 1;
}

static int package_version_parse(const char *text, size_t capacity,
                                  uint32_t parts[3]) {
    if (!text || !parts) return 0;
    size_t length = bounded_length(text, capacity);
    if (!length || length >= capacity) return 0;
    size_t cursor = 0u;
    for (size_t component = 0u; component < 3u; ++component) {
        size_t start = cursor;
        uint64_t value = 0u;
        while (cursor < length && text[cursor] >= '0' && text[cursor] <= '9') {
            uint32_t digit = (uint32_t)(text[cursor] - '0');
            if (value > (UINT32_MAX - digit) / 10u) return 0;
            value = value * 10u + digit;
            ++cursor;
        }
        if (cursor == start ||
            (cursor - start > 1u && text[start] == '0'))
            return 0;
        parts[component] = (uint32_t)value;
        if (component < 2u) {
            if (cursor >= length || text[cursor] != '.') return 0;
            ++cursor;
        } else if (cursor != length) {
            return 0;
        }
    }
    return 1;
}

static int package_version_compare(const char *left, size_t left_capacity,
                                   const char *right, size_t right_capacity,
                                   int *comparison) {
    if (!comparison) return 0;
    uint32_t left_parts[3], right_parts[3];
    if (!package_version_parse(left, left_capacity, left_parts) ||
        !package_version_parse(right, right_capacity, right_parts))
        return 0;
    for (size_t i = 0u; i < 3u; ++i) {
        if (left_parts[i] < right_parts[i]) {
            *comparison = -1;
            return 1;
        }
        if (left_parts[i] > right_parts[i]) {
            *comparison = 1;
            return 1;
        }
    }
    *comparison = 0;
    return 1;
}

static int manifest_valid(const editek_package_manifest_t *manifest) {
    uint32_t version_parts[3];
    if (!manifest || (manifest->flags & ~EDI_PROCESS_CAP_ALL) ||
        !package_version_parse(manifest->version, sizeof(manifest->version),
                               version_parts) ||
        manifest->reserved ||
        !valid_component(manifest->app_id, sizeof(manifest->app_id),
                         EDI_PACKAGE_APP_ID_MAX, 1) ||
        !valid_display_text(manifest->display_name,
                            sizeof(manifest->display_name),
                            EDI_PACKAGE_DISPLAY_NAME_MAX) ||
        !valid_component(manifest->version, sizeof(manifest->version),
                         EDI_PACKAGE_VERSION_TEXT_MAX, 1) ||
        !valid_component(manifest->executable_name,
                         sizeof(manifest->executable_name),
                         EDI_PACKAGE_EXECUTABLE_NAME_MAX, 1))
        return 0;

    size_t name_length = bounded_length(manifest->executable_name,
                                        sizeof(manifest->executable_name));
    return name_length > 4 &&
           manifest->executable_name[name_length - 4] == '.' &&
           manifest->executable_name[name_length - 3] == 'E' &&
           manifest->executable_name[name_length - 2] == 'D' &&
           manifest->executable_name[name_length - 1] == 'X';
}

int editek_package_validate(const void *package, size_t package_size,
                            editek_package_info_t *out) {
    if (!package || !out || package_size < sizeof(editek_package_header_t))
        return 0;

    const uint8_t *bytes = (const uint8_t *)package;
    const editek_package_header_t *header =
        (const editek_package_header_t *)bytes;
    if (!bytes_match(header->magic, PACKAGE_MAGIC, 8) ||
        header->version != EDI_PACKAGE_VERSION ||
        header->architecture != EDI_PACKAGE_ARCH_X86_64 ||
        header->header_size != sizeof(*header) ||
        header->manifest_size != sizeof(editek_package_manifest_t) ||
        header->package_size != package_size ||
        !range_valid(header->manifest_offset, header->manifest_size,
                     package_size) ||
        !range_valid(header->executable_offset, header->executable_size,
                     package_size) ||
        header->manifest_offset < header->header_size ||
        header->executable_offset <
            header->manifest_offset + header->manifest_size ||
        header->executable_size == 0 ||
        header->executable_size > EDITEKFS_MAX_FILE_SIZE ||
        header->executable_offset + header->executable_size != package_size)
        return 0;

    if (header->manifest_offset + header->manifest_size >
        header->executable_offset)
        return 0;

    const editek_package_manifest_t *manifest =
        (const editek_package_manifest_t *)(bytes + header->manifest_offset);
    const uint8_t *executable = bytes + header->executable_offset;
    if (!manifest_valid(manifest) ||
        header->checksum != hash_package_payload(
            (const uint8_t *)manifest, sizeof(*manifest),
            executable, (size_t)header->executable_size))
        return 0;

    editek_elf_image_info_t elf_info;
    if (!editek_executable_validate(executable, (size_t)header->executable_size,
                             &elf_info))
        return 0;

    out->manifest = manifest;
    out->executable = executable;
    out->executable_size = (size_t)header->executable_size;
    return 1;
}

static int names_equal(const char *a, const char *b) {
    size_t i = 0;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}

static int ensure_directory(int parent, const char *path,
                            const char *name, int *node_out,
                            int *created_out) {
    if (!path || !name || !node_out || !created_out) return 0;
    *created_out = 0;
    int node = vfs_find_path(path);
    if (node >= 0) {
        const vfs_node_t *entry = vfs_get(node);
        if (!entry || entry->type != VFS_DIRECTORY) return 0;
        *node_out = node;
        return 1;
    }
    node = vfs_create_directory(parent, name);
    if (node < 0) return 0;
    *node_out = node;
    *created_out = 1;
    return 1;
}

static int ensure_app_data_directory(const char *app_id) {
    int user = -1, appdata = -1, data = -1;
    int created_user = 0, created_appdata = 0, created_data = 0;
    if (!ensure_directory(0, "/USER", "USER", &user, &created_user))
        return 0;
    if (!ensure_directory(user, "/USER/APPDATA", "APPDATA",
                          &appdata, &created_appdata))
        goto rollback;
    char path[EDI_PROCESS_DATA_ROOT_MAX + 1u];
    const char prefix[] = "/USER/APPDATA/";
    size_t offset = sizeof(prefix) - 1u;
    size_t id_length = bounded_length(app_id, EDI_PACKAGE_APP_ID_MAX + 1u);
    if (offset + id_length > sizeof(path) - 1u) goto rollback;
    for (size_t i = 0; i < offset; ++i) path[i] = prefix[i];
    for (size_t i = 0; i < id_length; ++i) path[offset + i] = app_id[i];
    path[offset + id_length] = 0;
    if (!ensure_directory(appdata, path, app_id, &data, &created_data))
        goto rollback;
    return 1;

rollback:
    if (created_data && data >= 0) (void)vfs_delete(data);
    if (created_appdata && appdata >= 0) (void)vfs_delete(appdata);
    if (created_user && user >= 0) (void)vfs_delete(user);
    return 0;
}

static int find_applications_directory(int *directory) {
    if (!directory) return 0;
    int node = vfs_find_path("/APPLICATIONS");
    if (node < 0) {
        *directory = -1;
        return 1;
    }
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || entry->type != VFS_DIRECTORY) return 0;
    *directory = node;
    return 1;
}

int editek_package_install(const void *package, size_t package_size,
                           editek_package_install_result_t *out) {
    editek_package_info_t info;
    if (!editekfs_is_mounted() ||
        !editek_package_validate(package, package_size, &info))
        return 0;

    int applications = -1;
    if (!find_applications_directory(&applications)) return 0;
    int created_applications = 0;
    if (applications < 0) {
        applications = vfs_create_directory(0, "APPLICATIONS");
        if (applications < 0) return 0;
        created_applications = 1;
    }

    size_t existing_count = vfs_child_count(applications);
    for (size_t i = 0; i < existing_count; ++i) {
        int child = vfs_child_at(applications, i);
        const vfs_node_t *entry = vfs_get(child);
        if (!entry) goto rollback_applications;
        if (names_equal(entry->name, info.manifest->app_id))
            goto rollback_applications;
    }

    int app_directory = vfs_create_directory(
        applications, info.manifest->app_id);
    int executable_node = -1;
    int manifest_node = -1;
    if (app_directory < 0) goto rollback_applications;

    executable_node = vfs_create_file(
        app_directory, info.manifest->executable_name, "");
    if (executable_node < 0) goto rollback_application;
    manifest_node = vfs_create_file(
        app_directory, EDI_PACKAGE_MANIFEST_NAME, "");
    if (manifest_node < 0) goto rollback_application;
    if (vfs_write_binary_file(executable_node, 0, info.executable,
                              info.executable_size) != info.executable_size)
        goto rollback_application;
    if (vfs_write_binary_file(manifest_node, 0, info.manifest,
                              sizeof(*info.manifest)) !=
        sizeof(*info.manifest))
        goto rollback_application;
    if (!ensure_app_data_directory(info.manifest->app_id))
        goto rollback_application;

    if (out) {
        out->applications_directory = applications;
        out->application_directory = app_directory;
        out->executable_node = executable_node;
        out->manifest_node = manifest_node;
    }
    return 1;

rollback_application:
    if (manifest_node >= 0) (void)vfs_delete(manifest_node);
    if (executable_node >= 0) (void)vfs_delete(executable_node);
    (void)vfs_delete(app_directory);
rollback_applications:
    if (created_applications) (void)vfs_delete(applications);
    return 0;
}

int editek_package_update_from_fat32(fat32_fs_t *source,
                                      const fat32_dirent_t *file,
                                      editek_package_install_result_t *out) {
    if (!source || !source->mounted || !file ||
        (file->attributes & 0x10u) || !file->size ||
        file->size > EDITEKFS_MAX_FILE_SIZE +
                     sizeof(editek_package_header_t) +
                     sizeof(editek_package_manifest_t))
        return 0;
    size_t name_length = bounded_length(file->name, sizeof(file->name));
    if (name_length < 4u) return 0;
    char e = file->name[name_length - 3u];
    char d = file->name[name_length - 2u];
    char p = file->name[name_length - 1u];
    if (file->name[name_length - 4u] != '.' ||
        (e != 'E' && e != 'e') || (d != 'D' && d != 'd') ||
        (p != 'P' && p != 'p'))
        return 0;

    size_t package_size = file->size;
    void *package = kmalloc(package_size);
    if (!package) return 0;
    int read_ok = fat32_read_file(source, file, 0, package, package_size);
    int updated = read_ok &&
        editek_package_update(package, package_size, out);
    kfree(package);
    return updated;
}

int editek_package_install_from_fat32(fat32_fs_t *source,
                                      const fat32_dirent_t *file,
                                      editek_package_install_result_t *out) {
    if (!source || !source->mounted || !file ||
        (file->attributes & 0x10u) || !file->size ||
        file->size > EDITEKFS_MAX_FILE_SIZE +
                     sizeof(editek_package_header_t) +
                     sizeof(editek_package_manifest_t))
        return 0;
    size_t name_length = bounded_length(file->name, sizeof(file->name));
    if (name_length < 4u) return 0;
    char e = file->name[name_length - 3u];
    char d = file->name[name_length - 2u];
    char p = file->name[name_length - 1u];
    if (file->name[name_length - 4u] != '.' ||
        (e != 'E' && e != 'e') || (d != 'D' && d != 'd') ||
        (p != 'P' && p != 'p'))
        return 0;

    size_t package_size = file->size;
    void *package = kmalloc(package_size);
    if (!package) return 0;
    int read_ok = fat32_read_file(source, file, 0, package, package_size);
    int installed = read_ok &&
        editek_package_install(package, package_size, out);
    kfree(package);
    return installed;
}

int editek_package_uninstall(const char *app_id) {
    if (!app_id || !editekfs_is_mounted() ||
        !valid_component(app_id, EDI_PACKAGE_APP_ID_MAX + 1u,
                         EDI_PACKAGE_APP_ID_MAX, 1))
        return 0;

    int applications = -1;
    if (!find_applications_directory(&applications) || applications < 0)
        return 0;

    char path[sizeof("/APPLICATIONS/") + EDI_PACKAGE_APP_ID_MAX];
    size_t offset = 0;
    const char prefix[] = "/APPLICATIONS/";
    for (size_t i = 0; i < sizeof(prefix) - 1u; ++i)
        path[offset++] = prefix[i];
    size_t app_length = bounded_length(app_id, EDI_PACKAGE_APP_ID_MAX + 1u);
    for (size_t i = 0; i < app_length; ++i)
        path[offset++] = app_id[i];
    path[offset] = 0;

    int app_directory = vfs_find_path(path);
    const vfs_node_t *directory = vfs_get(app_directory);
    if (!directory || directory->type != VFS_DIRECTORY) return 0;

    int children[EDITEKFS_MAX_NODES];
    size_t child_count = vfs_child_count(app_directory);
    if (child_count > EDITEKFS_MAX_NODES) return 0;
    for (size_t i = 0; i < child_count; ++i) {
        int child = vfs_child_at(app_directory, i);
        const vfs_node_t *entry = vfs_get(child);
        if (!entry || entry->type != VFS_FILE) return 0;
        children[i] = child;
    }
    for (size_t i = 0; i < child_count; ++i)
        if (!vfs_delete(children[i])) return 0;
    return vfs_delete(app_directory);
}

static int find_installed_executable(const char *app_id,
                                     int *executable_node,
                                     editek_package_manifest_t *manifest_out) {
    int applications = -1;
    if (!find_applications_directory(&applications) || applications < 0)
        return 0;

    int app_directory = -1;
    for (unsigned i = 1; i < EDITEKFS_MAX_NODES; ++i) {
        editekfs_node_t node;
        if (!editekfs_read_node(i, &node)) return 0;
        if (node.type && node.parent == applications &&
            names_equal(node.name, app_id)) {
            if (node.type != 1u || app_directory >= 0) return 0;
            app_directory = (int)i;
        }
    }
    if (app_directory < 0) return 0;

    int manifest_node = -1;
    for (unsigned i = 1; i < EDITEKFS_MAX_NODES; ++i) {
        editekfs_node_t node;
        if (!editekfs_read_node(i, &node)) return 0;
        if (node.type && node.parent == app_directory &&
            names_equal(node.name, EDI_PACKAGE_MANIFEST_NAME)) {
            if (node.type != 2u || manifest_node >= 0) return 0;
            manifest_node = (int)i;
        }
    }
    if (manifest_node < 0) return 0;

    editekfs_node_t manifest_file;
    if (!editekfs_read_node((unsigned)manifest_node, &manifest_file) ||
        manifest_file.file_size != sizeof(editek_package_manifest_t))
        return 0;
    editek_package_manifest_t manifest;
    if (!editekfs_file_read((unsigned)manifest_node, 0, &manifest,
                            sizeof(manifest)) ||
        !manifest_valid(&manifest) ||
        !names_equal(manifest.app_id, app_id))
        return 0;
    if (manifest_out) {
        volatile uint8_t *destination = (volatile uint8_t *)manifest_out;
        const volatile uint8_t *source =
            (const volatile uint8_t *)&manifest;
        for (size_t i = 0; i < sizeof(manifest); ++i)
            destination[i] = source[i];
    }

    int found = -1;
    for (unsigned i = 1; i < EDITEKFS_MAX_NODES; ++i) {
        editekfs_node_t node;
        if (!editekfs_read_node(i, &node)) return 0;
        if (node.type == 2u && node.parent == app_directory &&
            names_equal(node.name, manifest.executable_name)) {
            if (found >= 0) return 0;
            found = (int)i;
        }
    }
    if (found < 0) return 0;
    *executable_node = found;
    return 1;
}

static int find_installed_manifest_node(int app_directory) {
    size_t count = vfs_child_count(app_directory);
    for (size_t i = 0; i < count; ++i) {
        int node = vfs_child_at(app_directory, i);
        const vfs_node_t *entry = vfs_get(node);
        if (entry && entry->type == VFS_FILE &&
            names_equal(entry->name, EDI_PACKAGE_MANIFEST_NAME))
            return node;
    }
    return -1;
}

int editek_package_update(const void *package, size_t package_size,
                          editek_package_install_result_t *out) {
    editek_package_info_t info;
    if (!editekfs_is_mounted() ||
        !editek_package_validate(package, package_size, &info))
        return 0;

    editek_package_manifest_t replacement_manifest;
    const volatile uint8_t *manifest_source =
        (const volatile uint8_t *)info.manifest;
    volatile uint8_t *manifest_copy =
        (volatile uint8_t *)&replacement_manifest;
    for (size_t i = 0; i < sizeof(replacement_manifest); ++i)
        manifest_copy[i] = manifest_source[i];
    const char *app_id = replacement_manifest.app_id;
    int applications = -1;
    if (!find_applications_directory(&applications) || applications < 0)
        return 0;

    int app_directory = -1;
    size_t count = vfs_child_count(applications);
    for (size_t i = 0; i < count; ++i) {
        int node = vfs_child_at(applications, i);
        const vfs_node_t *entry = vfs_get(node);
        if (entry && entry->type == VFS_DIRECTORY &&
            names_equal(entry->name, app_id)) {
            app_directory = node;
            break;
        }
    }
    if (app_directory < 0) return 0;

    int old_executable = -1;
    editek_package_manifest_t old_manifest;
    if (!find_installed_executable(app_id, &old_executable, &old_manifest))
        return 0;
    int version_order = 0;
    if (!package_version_compare(replacement_manifest.version,
                                 sizeof(replacement_manifest.version),
                                 old_manifest.version, sizeof(old_manifest.version),
                                 &version_order) || version_order <= 0)
        return 0;
    int old_manifest_node = find_installed_manifest_node(app_directory);
    if (old_manifest_node < 0 || !ensure_app_data_directory(app_id))
        return 0;

    static const char new_executable_name[] = ".EDITEK-NEW-EXE";
    static const char new_manifest_name[] = ".EDITEK-NEW-MAN";
    static const char old_executable_name[] = ".EDITEK-OLD-EXE";
    static const char old_manifest_name[] = ".EDITEK-OLD-MAN";

    int staged_executable = vfs_create_file(app_directory,
                                             new_executable_name, "");
    if (staged_executable < 0) return 0;
    int staged_manifest = vfs_create_file(app_directory,
                                           new_manifest_name, "");
    if (staged_manifest < 0) {
        (void)vfs_delete(staged_executable);
        return 0;
    }
    if (vfs_write_binary_file(staged_executable, 0, info.executable,
                              info.executable_size) != info.executable_size ||
        vfs_write_binary_file(staged_manifest, 0, &replacement_manifest,
                              sizeof(replacement_manifest)) !=
            sizeof(replacement_manifest)) {
        (void)vfs_delete(staged_manifest);
        (void)vfs_delete(staged_executable);
        return 0;
    }

    int old_executable_moved = 0;
    int old_manifest_moved = 0;
    int new_executable_promoted = 0;
    int new_manifest_promoted = 0;

    if (!vfs_rename(old_executable, old_executable_name)) goto rollback;
    old_executable_moved = 1;
    if (!vfs_rename(old_manifest_node, old_manifest_name)) goto rollback;
    old_manifest_moved = 1;
    if (!vfs_rename(staged_executable, replacement_manifest.executable_name))
        goto rollback;
    new_executable_promoted = 1;
    if (!vfs_rename(staged_manifest, EDI_PACKAGE_MANIFEST_NAME))
        goto rollback;
    new_manifest_promoted = 1;

    /* The replacement is active; stale backup cleanup is best-effort. */
    (void)vfs_delete(old_manifest_node);
    (void)vfs_delete(old_executable);
    if (out) {
        out->applications_directory = applications;
        out->application_directory = app_directory;
        out->executable_node = staged_executable;
        out->manifest_node = staged_manifest;
    }
    return 1;

rollback:
    if (new_manifest_promoted)
        (void)vfs_rename(staged_manifest, new_manifest_name);
    if (new_executable_promoted)
        (void)vfs_rename(staged_executable, new_executable_name);
    if (old_manifest_moved)
        (void)vfs_rename(old_manifest_node, EDI_PACKAGE_MANIFEST_NAME);
    if (old_executable_moved)
        (void)vfs_rename(old_executable,
                         old_manifest.executable_name);
    (void)vfs_delete(staged_manifest);
    (void)vfs_delete(staged_executable);
    return 0;
}

int editek_package_get_manifest(const char *app_id,
                                editek_package_manifest_t *manifest_out) {
    if (!app_id || !manifest_out) return 0;
    int executable_node = -1;
    return find_installed_executable(app_id, &executable_node, manifest_out);
}

int editek_package_load(const char *app_id,
                        editek_process_manager_t *processes,
                        editek_process_t **process_out,
                        editek_elf_loaded_image_t *image_out) {
    if (!app_id || !processes || !processes->initialized ||
        !process_out || !image_out ||
        !valid_component(app_id, EDI_PACKAGE_APP_ID_MAX + 1u,
                         EDI_PACKAGE_APP_ID_MAX, 1) ||
        !editekfs_is_mounted())
        return 0;

    int executable_node = -1;
    editek_package_manifest_t manifest;
    if (!find_installed_executable(app_id, &executable_node, &manifest) ||
        !ensure_app_data_directory(app_id))
        return 0;

    editekfs_node_t executable;
    if (!editekfs_read_node((unsigned)executable_node, &executable) ||
        executable.type != 2u || !executable.file_size ||
        executable.file_size > EDITEKFS_MAX_FILE_SIZE ||
        executable.file_size > SIZE_MAX)
        return 0;

    size_t image_size = (size_t)executable.file_size;
    void *image = kmalloc(image_size);
    if (!image) return 0;
    if (!editekfs_file_read((unsigned)executable_node, 0, image, image_size)) {
        kfree(image);
        return 0;
    }

    editek_process_t *process =
        editek_process_create(processes, 0, app_id);
    if (!process) {
        kfree(image);
        return 0;
    }

    editek_elf_loaded_image_t loaded;
    const uint64_t user_stack_top = 0x00007FFFFFFF0000ULL;
    int success = editek_executable_load(process, image, image_size,
                                  user_stack_top, &loaded);
    kfree(image);
    if (!success) {
        uint32_t pid = process->pid;
        (void)editek_process_exit(process, -1);
        (void)editek_process_reap(processes, pid);
        return 0;
    }
    char data_root[EDI_PROCESS_DATA_ROOT_MAX + 1u];
    const char data_prefix[] = "/USER/APPDATA/";
    size_t prefix_length = sizeof(data_prefix) - 1u;
    size_t app_id_length = bounded_length(app_id,
                                          EDI_PACKAGE_APP_ID_MAX + 1u);
    if (prefix_length + app_id_length > EDI_PROCESS_DATA_ROOT_MAX) {
        uint32_t pid = process->pid;
        (void)editek_process_exit(process, -1);
        (void)editek_process_reap(processes, pid);
        return 0;
    }
    for (size_t i = 0; i < prefix_length; ++i) data_root[i] = data_prefix[i];
    for (size_t i = 0; i < app_id_length; ++i)
        data_root[prefix_length + i] = app_id[i];
    data_root[prefix_length + app_id_length] = 0;
    int data_node = vfs_find_path(data_root);
    const vfs_node_t *data_entry = vfs_get(data_node);
    if (!data_entry || data_entry->type != VFS_DIRECTORY) {
        uint32_t pid = process->pid;
        (void)editek_process_exit(process, -1);
        (void)editek_process_reap(processes, pid);
        return 0;
    }
    for (size_t i = 0; i <= prefix_length + app_id_length; ++i)
        process->app_data_root[i] = data_root[i];
    process->capabilities = manifest.flags;

    *process_out = process;
    *image_out = loaded;
    return 1;
}

typedef struct {
    uint64_t entry;
    uint64_t stack_top;
} package_user_entry_context_t;

static void package_user_entry(void *argument) {
    package_user_entry_context_t *context =
        (package_user_entry_context_t *)argument;
    uint64_t entry = context->entry;
    uint64_t stack_top = context->stack_top;
    kfree(context);
    editek_enter_user_mode(entry, stack_top);
}

int editek_package_start(const char *app_id,
                         editek_process_manager_t *processes,
                         editek_thread_manager_t *threads,
                         editek_process_t **process_out) {
    if (!app_id || !processes || !threads || !threads->initialized ||
        !process_out || !scheduler_bind_thread_manager(threads))
        return 0;

    editek_process_t *process = 0;
    editek_elf_loaded_image_t image;
    if (!editek_package_load(app_id, processes, &process, &image))
        return 0;

    package_user_entry_context_t *context =
        kmalloc(sizeof(*context));
    if (!context) {
        uint32_t pid = process->pid;
        (void)editek_process_exit(process, -1);
        (void)editek_process_reap(processes, pid);
        return 0;
    }
    context->entry = image.entry;
    context->stack_top = image.stack_top;

    editek_thread_t *thread = scheduler_create_thread(
        process->pid, app_id, package_user_entry, context);
    if (!thread) {
        kfree(context);
        uint32_t pid = process->pid;
        (void)editek_process_exit(process, -1);
        (void)editek_process_reap(processes, pid);
        return 0;
    }

    if (!scheduler_enable_preemption()) {
        kfree(context);
        thread->argument = 0;
        (void)editek_thread_exit(thread, -1);
        (void)editek_thread_reap(threads, thread->tid);
        uint32_t pid = process->pid;
        (void)editek_process_exit(process, -1);
        (void)editek_process_reap(processes, pid);
        return 0;
    }

    *process_out = process;
    return 1;
}
