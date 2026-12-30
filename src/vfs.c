#include "vfs.h"
#include "editekfs.h"

extern void boot_diag(const char *s);

/*
 * Fixed-capacity RAM filesystem. No heap is required in this early kernel.
 * Names and file contents live in owned buffers so they can be edited.
 * Storage is volatile and resets on reboot.
 */
static vfs_node_t nodes[VFS_MAX_NODES];
static char name_storage[VFS_MAX_NODES][VFS_NAME_MAX + 1];
static char content_storage[VFS_MAX_NODES][VFS_CONTENT_MAX];
static size_t node_count;
static size_t text_length(const char *s);
static void text_copy(char *dst, const char *src, size_t capacity);
static int storage_active;
static editekfs_node_t disk_nodes[VFS_MAX_NODES];

static int persist_node(size_t id) {
    if (!storage_active) return 1;
    editekfs_node_t disk = {0};
    if (nodes[id].type == VFS_UNUSED)
        return editekfs_write_node((unsigned)id, &disk);
    if (!editekfs_read_node((unsigned)id, &disk)) return 0;

    disk.type = (uint8_t)nodes[id].type;
    disk.parent = (int16_t)nodes[id].parent;
    text_copy(disk.name, nodes[id].name, sizeof(disk.name));
    if (nodes[id].type == VFS_DIRECTORY) {
        disk.file_size = 0;
        disk.data_lba = 0;
        disk.data_sectors = 0;
        for (size_t i = 0; i < sizeof(disk.content); ++i) disk.content[i] = 0;
    } else if (nodes[id].size < VFS_CONTENT_MAX) {
        disk.file_size = nodes[id].size;
        disk.data_lba = 0;
        disk.data_sectors = 0;
        for (size_t i = 0; i < sizeof(disk.content); ++i) disk.content[i] = 0;
        for (size_t i = 0; i < nodes[id].size; ++i)
            disk.content[i] = content_storage[id][i];
    } else {
        /* Renames/moves preserve the on-disk bytes and any external extent. */
        if (disk.file_size != nodes[id].size) return 0;
        if (disk.file_size > EDITEKFS_CONTENT_MAX && !disk.data_sectors)
            return 0;
    }
    return editekfs_write_node((unsigned)id, &disk);
}

int vfs_storage_ready(void) { return storage_active; }

int vfs_attach_storage(block_device_t *device) {
    storage_active = 0;
    /* VFS storage is writable: never report readiness for a read-only mount. */
    if (!device || !device->write || !device->flush) return 0;
    if (!editekfs_mount(device)) return 0;
    for (size_t i = 0; i < VFS_MAX_NODES; ++i) {
        if (!editekfs_read_node((unsigned)i, &disk_nodes[i])) return 0;
    }
    if (disk_nodes[0].type != VFS_DIRECTORY || disk_nodes[0].parent != -1 ||
        disk_nodes[0].name[0] == 0) return 0;
    for (size_t i = 0; i < VFS_MAX_NODES; ++i) {
        editekfs_node_t *entry = &disk_nodes[i];
        if (!entry->type) continue;
        if (entry->type != VFS_DIRECTORY && entry->type != VFS_FILE) return 0;
        if (i && (entry->parent < 0 || entry->parent >= (int)VFS_MAX_NODES ||
                  disk_nodes[entry->parent].type != VFS_DIRECTORY)) return 0;
        for (size_t j = 0; j < i; ++j) {
            if (disk_nodes[j].type && disk_nodes[j].parent == entry->parent) {
                size_t k = 0;
                while (entry->name[k] && disk_nodes[j].name[k] &&
                       entry->name[k] == disk_nodes[j].name[k]) ++k;
                if (entry->name[k] == disk_nodes[j].name[k]) return 0;
            }
        }
    }
    for (size_t i = 0; i < VFS_MAX_NODES; ++i) {
        text_copy(name_storage[i], disk_nodes[i].name, sizeof(name_storage[i]));
        text_copy(content_storage[i], disk_nodes[i].content, sizeof(content_storage[i]));
        nodes[i].name = name_storage[i];
        nodes[i].content = disk_nodes[i].type == VFS_FILE ? content_storage[i] : 0;
        nodes[i].parent = disk_nodes[i].type ? disk_nodes[i].parent : -1;
        nodes[i].type = (vfs_type_t)disk_nodes[i].type;
        nodes[i].size = disk_nodes[i].type == VFS_FILE
            ? (size_t)disk_nodes[i].file_size : 0;
    }
    node_count = VFS_MAX_NODES;
    storage_active = 1;
    return 1;
}

static size_t text_length(const char *s) {
    size_t n = 0;
    if (!s) return 0;
    while (s[n]) ++n;
    return n;
}

static int text_equal(const char *a, const char *b) {
    size_t i = 0;
    if (!a || !b) return 0;
    while (a[i] && b[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}

static void text_copy(char *dst, const char *src, size_t capacity) {
    size_t i = 0;
    if (!capacity) return;
    if (src) while (src[i] && i + 1 < capacity) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0;
}

static int valid_name(const char *name) {
    size_t n = text_length(name);
    if (!n || n > VFS_NAME_MAX ||
        (n == 1u && name[0] == '.') ||
        (n == 2u && name[0] == '.' && name[1] == '.'))
        return 0;
    for (size_t i = 0; i < n; ++i)
        if ((unsigned char)name[i] < 0x20u ||
            (unsigned char)name[i] == 0x7Fu ||
            name[i] == '/' || name[i] == '\\')
            return 0;
    return 1;
}

static int name_available(int parent, const char *name, int except_node) {
    for (size_t i = 0; i < node_count; ++i)
        if ((int)i != except_node && nodes[i].type != VFS_UNUSED &&
            nodes[i].parent == parent && text_equal(nodes[i].name, name))
            return 0;
    return 1;
}

void vfs_init(void) {
    storage_active = 0;
    boot_diag("EDITEK VFS: INIT ENTERED\r\n");
    static const vfs_node_t initial[] = {
        {"EDITEK", 0, -1, VFS_DIRECTORY, 0},
        {"DOCUMENTS", 0, 0, VFS_DIRECTORY, 0},
        {"WELCOME.TXT", "WELCOME TO EDITEK OS. THIS IS A SAMPLE FILE IN THE RAM FILESYSTEM.", 1, VFS_FILE, 0},
        {"SYSTEM", 0, 0, VFS_DIRECTORY, 0},
        {"README.TXT", "EDITEK OS IS AN INDEPENDENT X86-64 OPERATING SYSTEM PROJECT.", 3, VFS_FILE, 0},
        {"PICTURES", 0, 0, VFS_DIRECTORY, 0},
        {"SAMPLE.TXT", "THE FILE MANAGER CAN BROWSE RAM FILESYSTEM CONTENTS.", 5, VFS_FILE, 0}
    };
    node_count = sizeof(initial) / sizeof(initial[0]);
    boot_diag("EDITEK VFS: NODE COUNT SET\r\n");
    for (size_t i = 0; i < node_count; ++i) {
        text_copy(name_storage[i], initial[i].name, sizeof(name_storage[i]));
        text_copy(content_storage[i], initial[i].content, sizeof(content_storage[i]));
        nodes[i].name = name_storage[i];
        nodes[i].content = initial[i].content ? content_storage[i] : 0;
        nodes[i].parent = initial[i].parent;
        nodes[i].type = initial[i].type;
        nodes[i].size = initial[i].type == VFS_FILE
            ? text_length(initial[i].content) : 0;
        boot_diag("EDITEK VFS: NODE COPY COMPLETE\r\n");
    }
    boot_diag("EDITEK VFS: DEFAULT NODES COPIED\r\n");
    for (size_t i = node_count; i < VFS_MAX_NODES; ++i) {
        nodes[i].type = VFS_UNUSED;
        nodes[i].name = name_storage[i];
        nodes[i].content = 0;
        nodes[i].parent = -1;
        nodes[i].size = 0;
        name_storage[i][0] = 0;
        content_storage[i][0] = 0;
    }
    boot_diag("EDITEK VFS: INIT COMPLETE\r\n");
}

int vfs_root(void) { return 0; }

int vfs_parent(int node) {
    if (node < 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED) return -1;
    return nodes[node].parent;
}

size_t vfs_child_count(int directory) {
    size_t count = 0;
    if (directory < 0 || (size_t)directory >= node_count ||
        nodes[directory].type != VFS_DIRECTORY) return 0;
    for (size_t i = 0; i < node_count; ++i)
        if (nodes[i].type != VFS_UNUSED && nodes[i].parent == directory) ++count;
    return count;
}

int vfs_child_at(int directory, size_t index) {
    if (directory < 0 || (size_t)directory >= node_count ||
        nodes[directory].type != VFS_DIRECTORY) return -1;
    for (size_t i = 0; i < node_count; ++i) {
        if (nodes[i].type != VFS_UNUSED && nodes[i].parent == directory) {
            if (index == 0) return (int)i;
            --index;
        }
    }
    return -1;
}

int vfs_find_path(const char *path) {
    if (!path || path[0] != '/') return -1;
    size_t length = text_length(path);
    if (!length || length > 255u) return -1;
    if (length == 1u) return vfs_root();
    int current = vfs_root();
    size_t position = 1u;
    while (position < length) {
        size_t start = position;
        while (position < length && path[position] != '/') ++position;
        size_t segment_length = position - start;
        if (!segment_length || segment_length > VFS_NAME_MAX ||
            (segment_length == 1u && path[start] == '.') ||
            (segment_length == 2u && path[start] == '.' &&
             path[start + 1u] == '.'))
            return -1;
        const vfs_node_t *directory = vfs_get(current);
        if (!directory || directory->type != VFS_DIRECTORY) return -1;
        int found = -1;
        for (size_t i = 0; i < vfs_child_count(current); ++i) {
            int child = vfs_child_at(current, i);
            const vfs_node_t *entry = vfs_get(child);
            if (!entry || !entry->name) continue;
            size_t name_length = text_length(entry->name);
            if (name_length != segment_length) continue;
            size_t j = 0;
            while (j < segment_length &&
                   entry->name[j] == path[start + j]) ++j;
            if (j == segment_length) { found = child; break; }
        }
        if (found < 0) return -1;
        current = found;
        if (position < length) {
            ++position;
            /* A single trailing slash is valid only for a directory path. */
            if (position == length) {
                const vfs_node_t *last = vfs_get(current);
                return last && last->type == VFS_DIRECTORY ? current : -1;
            }
        }
    }
    return current;
}

const vfs_node_t *vfs_get(int node) {
    if (node < 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED) return 0;
    return &nodes[node];
}

static int allocate_node(int parent, const char *name, vfs_type_t type,
                         const char *content) {
    if (parent < 0 || (size_t)parent >= node_count ||
        nodes[parent].type != VFS_DIRECTORY || !valid_name(name) ||
        !name_available(parent, name, -1))
        return -1;
    size_t id = 0;
    while (id < VFS_MAX_NODES && nodes[id].type != VFS_UNUSED) ++id;
    if (id == VFS_MAX_NODES) return -1;
    if (id >= node_count) node_count = id + 1;
    text_copy(name_storage[id], name, sizeof(name_storage[id]));
    text_copy(content_storage[id], content, sizeof(content_storage[id]));
    nodes[id].name = name_storage[id];
    nodes[id].content = type == VFS_FILE ? content_storage[id] : 0;
    nodes[id].parent = parent;
    nodes[id].type = type;
    nodes[id].size = type == VFS_FILE ? text_length(content) : 0;
    if (!persist_node(id)) {
        nodes[id].type = VFS_UNUSED;
        nodes[id].content = 0;
        nodes[id].parent = -1;
        nodes[id].size = 0;
        name_storage[id][0] = 0;
        content_storage[id][0] = 0;
        if (id + 1 == node_count && id >= 7) node_count = id;
        return -1;
    }
    return (int)id;
}

int vfs_create_directory(int parent, const char *name) {
    return allocate_node(parent, name, VFS_DIRECTORY, 0);
}

int vfs_create_file(int parent, const char *name, const char *content) {
    if (!content) return -1;
    return vfs_create_file_data(parent, name, content, text_length(content));
}

int vfs_create_file_data(int parent, const char *name,
                         const void *data, size_t size) {
    if (!data && size) return -1;
    int node = allocate_node(parent, name, VFS_FILE, "");
    if (node < 0) return -1;
    if (!vfs_write_file_data(node, data, size)) {
        (void)vfs_delete(node);
        return -1;
    }
    return node;
}

int vfs_rename(int node, const char *name) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || !valid_name(name) ||
        !name_available(nodes[node].parent, name, node)) return 0;
    char old_name[VFS_NAME_MAX + 1];
    text_copy(old_name, name_storage[node], sizeof(old_name));
    text_copy(name_storage[node], name, sizeof(name_storage[node]));
    if (!persist_node((size_t)node)) {
        text_copy(name_storage[node], old_name, sizeof(name_storage[node]));
        return 0;
    }
    return 1;
}

int vfs_write_file(int node, const char *content) {
    if (!content) return 0;
    return vfs_write_file_data(node, content, text_length(content));
}

int vfs_write_file_data(int node, const void *data, size_t size) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE || (!data && size)) return 0;

    char preview_buffer[VFS_CONTENT_MAX] = {0};
    size_t preview = size < VFS_CONTENT_MAX - 1u
        ? size : VFS_CONTENT_MAX - 1u;
    const uint8_t *bytes = (const uint8_t *)data;
    for (size_t i = 0; i < preview; ++i) preview_buffer[i] = (char)bytes[i];

    if (storage_active) {
        if (!editekfs_write_file((unsigned)node, data, size)) return 0;
        for (size_t i = 0; i < VFS_CONTENT_MAX; ++i)
            content_storage[node][i] = preview_buffer[i];
        nodes[node].content = content_storage[node];
        nodes[node].size = size;
        return 1;
    }

    if (size >= VFS_CONTENT_MAX) return 0;
    for (size_t i = 0; i < VFS_CONTENT_MAX; ++i)
        content_storage[node][i] = preview_buffer[i];
    nodes[node].content = content_storage[node];
    nodes[node].size = size;
    return 1;
}

int vfs_read_file_data(int node, uint64_t offset, void *buffer,
                       size_t length, size_t *bytes_read) {
    if (bytes_read) *bytes_read = 0;
    if (!bytes_read || (!buffer && length) || node < 0 ||
        (size_t)node >= node_count || nodes[node].type != VFS_FILE)
        return 0;
    if (storage_active)
        return editekfs_read_file((unsigned)node, offset, buffer, length,
                                  bytes_read);
    if (offset > nodes[node].size) return 0;
    uint64_t remaining = (uint64_t)nodes[node].size - offset;
    size_t amount = remaining < length ? (size_t)remaining : length;
    const uint8_t *source = (const uint8_t *)content_storage[node];
    uint8_t *destination = (uint8_t *)buffer;
    for (size_t i = 0; i < amount; ++i)
        destination[i] = source[(size_t)offset + i];
    *bytes_read = amount;
    return 1;
}

size_t vfs_read_file(int node, char *buffer, size_t capacity) {
    if (!buffer || !capacity) return 0;
    size_t copied = 0;
    if (!vfs_read_file_data(node, 0, buffer, capacity - 1, &copied)) {
        buffer[0] = 0;
        return 0;
    }
    buffer[copied] = 0;
    return copied;
}

/* Return true if candidate is directory itself or one of its descendants. */
static int is_descendant(int candidate, int directory) {
    int current = candidate;
    for (size_t depth = 0; depth < VFS_MAX_NODES && current >= 0; ++depth) {
        if (current == directory) return 1;
        if ((size_t)current >= node_count || nodes[current].type == VFS_UNUSED)
            return 0;
        current = nodes[current].parent;
    }
    return 0;
}

int vfs_move(int node, int new_parent) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || new_parent < 0 ||
        (size_t)new_parent >= node_count ||
        nodes[new_parent].type != VFS_DIRECTORY ||
        is_descendant(new_parent, node) ||
        !name_available(new_parent, nodes[node].name, node)) return 0;
    int old_parent = nodes[node].parent;
    nodes[node].parent = new_parent;
    if (!persist_node((size_t)node)) {
        nodes[node].parent = old_parent;
        return 0;
    }
    return 1;
}

int vfs_copy_file(int node, int new_parent, const char *new_name) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE || new_parent < 0 ||
        (size_t)new_parent >= node_count ||
        nodes[new_parent].type != VFS_DIRECTORY) return -1;

    if (storage_active) {
        int copy = allocate_node(new_parent, new_name, VFS_FILE, "");
        if (copy < 0) return -1;
        if (!editekfs_copy_file((unsigned)node, (unsigned)copy)) {
            (void)vfs_delete(copy);
            return -1;
        }
        editekfs_node_t metadata;
        if (!editekfs_read_node((unsigned)copy, &metadata)) {
            (void)vfs_delete(copy);
            return -1;
        }
        nodes[copy].size = (size_t)metadata.file_size;
        for (size_t i = 0; i < VFS_CONTENT_MAX; ++i) content_storage[copy][i] = 0;
        size_t preview = nodes[copy].size < VFS_CONTENT_MAX - 1u
            ? nodes[copy].size : VFS_CONTENT_MAX - 1u;
        for (size_t i = 0; i < preview; ++i)
            content_storage[copy][i] = metadata.content[i];
        nodes[copy].content = content_storage[copy];
        return copy;
    }

    if (nodes[node].size >= VFS_CONTENT_MAX) return -1;
    uint8_t copy_buffer[VFS_CONTENT_MAX];
    size_t copied = 0;
    if (!vfs_read_file_data(node, 0, copy_buffer, nodes[node].size, &copied) ||
        copied != nodes[node].size) return -1;
    return vfs_create_file_data(new_parent, new_name, copy_buffer, copied);
}

static int vfs_copy_node_recursive(int source, int new_parent,
                                      const char *new_name, int *created,
                                      size_t *created_count, uint8_t *visiting,
                                      size_t depth) {
    if (depth >= VFS_MAX_NODES || source <= 0 ||
        (size_t)source >= node_count || new_parent < 0 ||
        (size_t)new_parent >= node_count ||
        nodes[new_parent].type != VFS_DIRECTORY ||
        nodes[source].type == VFS_UNUSED) return -1;

    int copy = -1;
    if (nodes[source].type == VFS_FILE)
        copy = vfs_copy_file(source, new_parent, new_name);
    else if (nodes[source].type == VFS_DIRECTORY)
        copy = vfs_create_directory(new_parent, new_name);
    if (copy < 0 || *created_count >= VFS_MAX_NODES) {
        if (copy >= 0) (void)vfs_delete(copy);
        return -1;
    }
    created[(*created_count)++] = copy;

    if (nodes[source].type != VFS_DIRECTORY) return copy;
    if (visiting[source]) return -1;
    visiting[source] = 1u;
    size_t children = vfs_child_count(source);
    for (size_t i = 0; i < children; ++i) {
        int child = vfs_child_at(source, i);
        if (child < 0 || (size_t)child >= node_count ||
            nodes[child].type == VFS_UNUSED ||
            vfs_copy_node_recursive(child, copy, name_storage[child],
                                    created, created_count, visiting,
                                    depth + 1u) < 0) {
            visiting[source] = 0u;
            return -1;
        }
    }
    visiting[source] = 0u;
    return copy;
}

int vfs_copy_node(int node, int new_parent, const char *new_name) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || new_parent < 0 ||
        (size_t)new_parent >= node_count ||
        nodes[new_parent].type != VFS_DIRECTORY ||
        !valid_name(new_name) || is_descendant(new_parent, node))
        return -1;

    int created[VFS_MAX_NODES];
    size_t created_count = 0u;
    uint8_t visiting[VFS_MAX_NODES] = {0};
    int result = vfs_copy_node_recursive(node, new_parent, new_name,
                                         created, &created_count,
                                         visiting, 0u);
    if (result >= 0) return result;

    /* Reverse order removes children before their newly-created parents. */
    while (created_count)
        (void)vfs_delete(created[--created_count]);
    return -1;
}

static int vfs_collect_delete_order(int node, int *order,
                                    size_t *count, uint8_t *visiting) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || visiting[node] ||
        *count >= VFS_MAX_NODES)
        return 0;
    visiting[node] = 1u;
    size_t children = vfs_child_count(node);
    for (size_t i = 0; i < children; ++i) {
        int child = vfs_child_at(node, i);
        if (child < 0 ||
            !vfs_collect_delete_order(child, order, count, visiting)) {
            visiting[node] = 0u;
            return 0;
        }
    }
    visiting[node] = 0u;
    order[(*count)++] = node;
    return 1;
}

int vfs_delete_tree(int node) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED)
        return 0;
    int order[VFS_MAX_NODES];
    uint8_t visiting[VFS_MAX_NODES] = {0};
    size_t count = 0u;
    if (!vfs_collect_delete_order(node, order, &count, visiting))
        return 0;

    /* Delete leaves first; a storage failure leaves only a valid partial tree. */
    for (size_t i = 0; i < count; ++i)
        if (!vfs_delete(order[i])) return 0;
    return 1;
}

int vfs_delete(int node) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || vfs_child_count(node) != 0) return 0;
    vfs_node_t old_node = nodes[node];
    char old_name[VFS_NAME_MAX + 1], old_content[VFS_CONTENT_MAX];
    text_copy(old_name, name_storage[node], sizeof(old_name));
    text_copy(old_content, content_storage[node], sizeof(old_content));
    nodes[node].type = VFS_UNUSED;
    nodes[node].content = 0;
    nodes[node].parent = -1;
    name_storage[node][0] = 0;
    content_storage[node][0] = 0;
    if (!persist_node((size_t)node)) {
        nodes[node] = old_node;
        text_copy(name_storage[node], old_name, sizeof(old_name));
        text_copy(content_storage[node], old_content, sizeof(old_content));
        nodes[node].name = name_storage[node];
        nodes[node].content = old_node.type == VFS_FILE ? content_storage[node] : 0;
        return 0;
    }
    return 1;
}
