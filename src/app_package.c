#include "app_package.h"
#include "editekfs.h"
#include "elf_loader.h"
#include "heap.h"
#include "scheduler.h"
#include "syscall.h"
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

static int manifest_valid(const editek_package_manifest_t *manifest) {
    if (!manifest || manifest->flags || manifest->reserved ||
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
    if (!editek_elf_validate(executable, (size_t)header->executable_size,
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

static int read_free_slots(int *slots, size_t needed) {
    size_t found = 0;
    for (unsigned i = 0; i < EDITEKFS_MAX_NODES && found < needed; ++i) {
        editekfs_node_t node;
        if (!editekfs_read_node(i, &node)) return 0;
        if (!node.type) slots[found++] = (int)i;
    }
    return found == needed;
}

static int find_applications_directory(int *directory) {
    editekfs_node_t root;
    if (!editekfs_read_node(0, &root) || root.type != 1u ||
        root.parent != -1) return 0;
    *directory = -1;
    for (unsigned i = 1; i < EDITEKFS_MAX_NODES; ++i) {
        editekfs_node_t node;
        if (!editekfs_read_node(i, &node)) return 0;
        if (node.type && node.parent == 0 &&
            names_equal(node.name, "APPLICATIONS")) {
            if (node.type != 1u || *directory >= 0) return 0;
            *directory = (int)i;
        }
    }
    return 1;
}

static int write_directory(unsigned id, int parent, const char *name) {
    editekfs_node_t node = {0};
    node.type = 1u;
    node.parent = (int16_t)parent;
    size_t i = 0;
    while (name[i] && i < sizeof(node.name) - 1u) {
        node.name[i] = name[i];
        ++i;
    }
    node.name[i] = 0;
    if (name[i]) return 0;
    return editekfs_write_node(id, &node);
}

static int write_file_node(unsigned id, int parent, const char *name) {
    editekfs_node_t node = {0};
    node.type = 2u;
    node.parent = (int16_t)parent;
    size_t i = 0;
    while (name[i] && i < sizeof(node.name) - 1u) {
        node.name[i] = name[i];
        ++i;
    }
    node.name[i] = 0;
    if (name[i]) return 0;
    return editekfs_write_node(id, &node);
}

static int delete_node(unsigned id) {
    editekfs_node_t empty = {0};
    return editekfs_write_node(id, &empty);
}

int editek_package_install(const void *package, size_t package_size,
                           editek_package_install_result_t *out) {
    editek_package_info_t info;
    if (!editekfs_is_mounted() ||
        !editek_package_validate(package, package_size, &info))
        return 0;

    int applications = -1;
    if (!find_applications_directory(&applications)) return 0;

    if (applications >= 0) {
        for (unsigned i = 1; i < EDITEKFS_MAX_NODES; ++i) {
            editekfs_node_t node;
            if (!editekfs_read_node(i, &node)) return 0;
            if (node.type && node.parent == applications &&
                names_equal(node.name, info.manifest->app_id))
                return 0;
        }
    }

    int slots[4];
    size_t required = applications < 0 ? 4u : 3u;
    if (!read_free_slots(slots, required)) return 0;

    size_t slot = 0;
    if (applications < 0) {
        applications = slots[slot++];
        if (!write_directory((unsigned)applications, 0, "APPLICATIONS"))
            return 0;
    }

    int app_directory = slots[slot++];
    int executable_node = slots[slot++];
    int manifest_node = slots[slot++];

    if (!write_directory((unsigned)app_directory, applications,
                         info.manifest->app_id))
        goto rollback;
    if (!write_file_node((unsigned)executable_node, app_directory,
                         info.manifest->executable_name))
        goto rollback;
    if (!write_file_node((unsigned)manifest_node, app_directory,
                         EDI_PACKAGE_MANIFEST_NAME))
        goto rollback;
    if (!editekfs_file_write((unsigned)executable_node, info.executable,
                             info.executable_size))
        goto rollback;
    if (!editekfs_file_write((unsigned)manifest_node, info.manifest,
                             sizeof(*info.manifest)))
        goto rollback;

    if (out) {
        out->applications_directory = applications;
        out->application_directory = app_directory;
        out->executable_node = executable_node;
        out->manifest_node = manifest_node;
    }
    return 1;

rollback:
    (void)delete_node((unsigned)manifest_node);
    (void)delete_node((unsigned)executable_node);
    (void)delete_node((unsigned)app_directory);
    if (required == 4u) (void)delete_node((unsigned)applications);
    return 0;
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

    int children[EDITEKFS_MAX_NODES];
    size_t child_count = 0;
    for (unsigned i = 1; i < EDITEKFS_MAX_NODES; ++i) {
        editekfs_node_t node;
        if (!editekfs_read_node(i, &node)) return 0;
        if (node.type && node.parent == app_directory) {
            if (node.type != 2u) return 0;
            children[child_count++] = (int)i;
        }
    }
    for (size_t i = 0; i < child_count; ++i)
        if (!delete_node((unsigned)children[i])) return 0;
    return delete_node((unsigned)app_directory);
}

static int find_installed_executable(const char *app_id,
                                     int *executable_node) {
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
    if (!find_installed_executable(app_id, &executable_node)) return 0;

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
    int success = editek_elf_load(process, image, image_size,
                                  user_stack_top, &loaded);
    kfree(image);
    if (!success) {
        uint32_t pid = process->pid;
        (void)editek_process_exit(process, -1);
        (void)editek_process_reap(processes, pid);
        return 0;
    }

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
