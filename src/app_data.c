#include "app_data.h"
#include "vfs.h"
#include <stddef.h>
#include <stdint.h>

static size_t app_text_length(const char *text) {
    size_t length = 0;
    if (!text) return 0;
    while (text[length]) ++length;
    return length;
}

static int safe_component(const char *text) {
    size_t length = app_text_length(text);
    if (!length || length > EDI_APP_DATA_NAME_MAX ||
        (length == 1u && text[0] == '.') ||
        (length == 2u && text[0] == '.' && text[1] == '.'))
        return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return 0;
    }
    return 1;
}

static void build_root_path(const char *application_id,
                            char path[7u + EDI_APP_DATA_NAME_MAX + 1u]) {
    static const char prefix[] = "/HOME/";
    size_t i = 0;
    while (prefix[i]) { path[i] = prefix[i]; ++i; }
    size_t j = 0;
    while (application_id[j]) path[i++] = application_id[j++];
    path[i] = 0;
}

static int build_file_path(const char *application_id, const char *name,
                           char path[7u + 2u * EDI_APP_DATA_NAME_MAX + 2u]) {
    if (!safe_component(application_id) || !safe_component(name)) return 0;
    build_root_path(application_id, path);
    size_t i = app_text_length(path);
    path[i++] = '/';
    size_t j = 0;
    while (name[j]) path[i++] = name[j++];
    path[i] = 0;
    return 1;
}

int editek_app_data_root_ensure(const char *application_id) {
    if (!safe_component(application_id)) return 0;
    int home = vfs_find_path("/HOME");
    if (home < 0) home = vfs_create_directory(vfs_root(), "HOME");
    const vfs_node_t *home_node = vfs_get(home);
    if (!home_node || home_node->type != VFS_DIRECTORY) return 0;

    char path[7u + EDI_APP_DATA_NAME_MAX + 1u];
    build_root_path(application_id, path);
    int directory = vfs_find_path(path);
    if (directory >= 0) {
        const vfs_node_t *node = vfs_get(directory);
        return node && node->type == VFS_DIRECTORY;
    }
    return vfs_create_directory(home, application_id) >= 0;
}

int editek_app_file_read(const char *application_id, const char *name,
                         void *buffer, size_t capacity, size_t *bytes_read) {
    if (bytes_read) *bytes_read = 0;
    if (!buffer || !capacity ||
        !editek_app_data_root_ensure(application_id))
        return 0;
    char path[7u + 2u * EDI_APP_DATA_NAME_MAX + 2u];
    if (!build_file_path(application_id, name, path)) return 0;
    int node = vfs_find_path(path);
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || entry->type != VFS_FILE) return 0;
    return vfs_read_file_data(node, 0, buffer, capacity, bytes_read);
}

int editek_app_file_write(const char *application_id, const char *name,
                          const void *data, size_t size) {
    if ((!data && size) || !size ||
        !editek_app_data_root_ensure(application_id))
        return 0;
    char path[7u + 2u * EDI_APP_DATA_NAME_MAX + 2u];
    if (!build_file_path(application_id, name, path)) return 0;
    int node = vfs_find_path(path);
    if (node >= 0) {
        const vfs_node_t *entry = vfs_get(node);
        return entry && entry->type == VFS_FILE &&
               vfs_write_file_data(node, data, size);
    }
    char root_path[7u + EDI_APP_DATA_NAME_MAX + 1u];
    build_root_path(application_id, root_path);
    int parent = vfs_find_path(root_path);
    if (parent < 0) return 0;
    return vfs_create_file_data(parent, name, data, size) >= 0;
}

int editek_app_file_delete(const char *application_id, const char *name) {
    if (!editek_app_data_root_ensure(application_id)) return 0;
    char path[7u + 2u * EDI_APP_DATA_NAME_MAX + 2u];
    if (!build_file_path(application_id, name, path)) return 0;
    int node = vfs_find_path(path);
    const vfs_node_t *entry = vfs_get(node);
    return entry && entry->type == VFS_FILE && vfs_delete(node);
}

int editek_app_file_list(const char *application_id,
                         editek_app_file_entry_t *entries,
                         size_t capacity, size_t *entry_count) {
    if (entry_count) *entry_count = 0;
    if (!entry_count || !entries || !capacity ||
        capacity > EDI_APP_FILE_LIST_MAX ||
        !editek_app_data_root_ensure(application_id))
        return 0;

    char root_path[7u + EDI_APP_DATA_NAME_MAX + 1u];
    build_root_path(application_id, root_path);
    int directory = vfs_find_path(root_path);
    const vfs_node_t *root = vfs_get(directory);
    if (!root || root->type != VFS_DIRECTORY) return 0;

    size_t required = 0;
    size_t children = vfs_child_count(directory);
    for (size_t i = 0; i < children; ++i) {
        int child = vfs_child_at(directory, i);
        const vfs_node_t *node = vfs_get(child);
        if (node && node->type == VFS_FILE) ++required;
    }
    *entry_count = required;
    if (required > capacity) return 0;

    size_t output = 0;
    for (size_t i = 0; i < children; ++i) {
        int child = vfs_child_at(directory, i);
        const vfs_node_t *node = vfs_get(child);
        if (!node || node->type != VFS_FILE) continue;
        if (!safe_component(node->name)) return 0;
        size_t length = app_text_length(node->name);
        if (length > EDI_APP_DATA_NAME_MAX) return 0;
        for (size_t j = 0; j <= length; ++j)
            entries[output].name[j] = node->name[j];
        entries[output].size = (uint64_t)node->size;
        ++output;
    }
    *entry_count = output;
    return 1;
}
