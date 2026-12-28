#include "vfs.h"
#include "editekfs.h"
#include "heap.h"

extern void boot_diag(const char *s);

/*
 * Fixed-capacity VFS metadata with a RAM fallback and EDITEKFS persistence.
 * Names and text previews live in owned buffers; persistent binary updates
 * use a bounded copy-on-write buffer from the kernel heap.
 */
static void vfs_zero_bytes(uint8_t *destination, size_t length) {
    for (size_t i = 0; i < length; ++i) destination[i] = 0;
}
static void vfs_copy_bytes(uint8_t *destination, const uint8_t *source,
                           size_t length) {
    for (size_t i = 0; i < length; ++i) destination[i] = source[i];
}

static vfs_node_t nodes[VFS_MAX_NODES];
static char name_storage[VFS_MAX_NODES][VFS_NAME_MAX + 1];
static char content_storage[VFS_MAX_NODES][VFS_CONTENT_MAX];
static size_t ram_file_sizes[VFS_MAX_NODES];
static size_t node_count;
static void text_copy(char *dst, const char *src, size_t capacity);
static int storage_active;
static editekfs_node_t disk_nodes[VFS_MAX_NODES];

static int persist_node(size_t id) {
    if (!storage_active) return 1;
    editekfs_node_t disk = {0};
    if (nodes[id].type != VFS_UNUSED) {
        disk.type = (uint8_t)nodes[id].type;
        disk.parent = (int16_t)nodes[id].parent;
        text_copy(disk.name, nodes[id].name, sizeof(disk.name));
        if (nodes[id].type == VFS_FILE) {
            disk.file_size = disk_nodes[id].file_size;
            disk.data_lba = disk_nodes[id].data_lba;
            disk.data_sectors = disk_nodes[id].data_sectors;
            size_t preview = disk.file_size < sizeof(disk.content) - 1u
                ? (size_t)disk.file_size : sizeof(disk.content) - 1u;
            vfs_copy_bytes((uint8_t *)disk.content,
                           (const uint8_t *)content_storage[id], preview);
            disk.content[preview] = 0;
        } else {
            text_copy(disk.content, nodes[id].content, sizeof(disk.content));
        }
    }
    if (!editekfs_write_node((unsigned)id, &disk)) return 0;
    return editekfs_read_node((unsigned)id, &disk_nodes[id]);
}

int vfs_attach_storage(block_device_t *device) {
    storage_active = 0;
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
    /* Every live node must reach the single root. This rejects directory
       cycles and disconnected subtrees before path traversal can loop. */
    for (size_t i = 1; i < VFS_MAX_NODES; ++i) {
        if (disk_nodes[i].type == VFS_UNUSED) continue;
        int current = (int)i;
        size_t depth = 0;
        while (current != 0 && depth < VFS_MAX_NODES) {
            if (current < 0 || current >= (int)VFS_MAX_NODES) return 0;
            current = disk_nodes[current].parent;
            if (current < 0 || current >= (int)VFS_MAX_NODES ||
                disk_nodes[current].type != VFS_DIRECTORY)
                return 0;
            ++depth;
        }
        if (current != 0) return 0;
    }

    for (size_t i = 0; i < VFS_MAX_NODES; ++i) {
        text_copy(name_storage[i], disk_nodes[i].name, sizeof(name_storage[i]));
        if (disk_nodes[i].type == VFS_FILE) {
            size_t preview = disk_nodes[i].file_size <
                sizeof(content_storage[i]) - 1u
                ? (size_t)disk_nodes[i].file_size
                : sizeof(content_storage[i]) - 1u;
            vfs_copy_bytes((uint8_t *)content_storage[i],
                           (const uint8_t *)disk_nodes[i].content, preview);
            content_storage[i][preview] = 0;
        } else {
            text_copy(content_storage[i], disk_nodes[i].content,
                      sizeof(content_storage[i]));
        }
        nodes[i].name = name_storage[i];
        nodes[i].content = disk_nodes[i].type == VFS_FILE ? content_storage[i] : 0;
        nodes[i].parent = disk_nodes[i].type ? disk_nodes[i].parent : -1;
        nodes[i].type = (vfs_type_t)disk_nodes[i].type;
        ram_file_sizes[i] = disk_nodes[i].type == VFS_FILE
            ? (size_t)disk_nodes[i].file_size : 0u;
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
    if (!n || n > VFS_NAME_MAX) return 0;
    for (size_t i = 0; i < n; ++i)
        if (name[i] == '/' || name[i] == '\\') return 0;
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
        {"EDITEK", 0, -1, VFS_DIRECTORY},
        {"DOCUMENTS", 0, 0, VFS_DIRECTORY},
        {"WELCOME.TXT", "WELCOME TO EDITEK OS. THIS IS A SAMPLE FILE IN THE RAM FILESYSTEM.", 1, VFS_FILE},
        {"SYSTEM", 0, 0, VFS_DIRECTORY},
        {"README.TXT", "EDITEK OS IS AN INDEPENDENT X86-64 OPERATING SYSTEM PROJECT.", 3, VFS_FILE},
        {"PICTURES", 0, 0, VFS_DIRECTORY},
        {"SAMPLE.TXT", "THE FILE MANAGER CAN BROWSE RAM FILESYSTEM CONTENTS.", 5, VFS_FILE}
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
        ram_file_sizes[i] = initial[i].type == VFS_FILE
            ? text_length(initial[i].content) : 0u;
        boot_diag("EDITEK VFS: NODE COPY COMPLETE\r\n");
    }
    boot_diag("EDITEK VFS: DEFAULT NODES COPIED\r\n");
    for (size_t i = node_count; i < VFS_MAX_NODES; ++i) {
        nodes[i].type = VFS_UNUSED;
        nodes[i].name = name_storage[i];
        nodes[i].content = 0;
        nodes[i].parent = -1;
        name_storage[i][0] = 0;
        content_storage[i][0] = 0;
        ram_file_sizes[i] = 0;
    }
    boot_diag("EDITEK VFS: INIT COMPLETE\r\n");
}

int vfs_root(void) { return 0; }


int vfs_find_path(const char *absolute_path) {
    if (!absolute_path || absolute_path[0] != '/') return -1;
    if (absolute_path[1] == 0) return 0;
    int current = 0;
    size_t position = 1u;
    while (absolute_path[position]) {
        char component[VFS_NAME_MAX + 1u];
        size_t length = 0;
        while (absolute_path[position] &&
               absolute_path[position] != '/') {
            if (length >= VFS_NAME_MAX) return -1;
            component[length++] = absolute_path[position++];
        }
        if (!length || (length == 1u && component[0] == '.') ||
            (length == 2u && component[0] == '.' && component[1] == '.'))
            return -1;
        component[length] = 0;
        if (nodes[current].type != VFS_DIRECTORY) return -1;
        int found = -1;
        for (size_t i = 0; i < node_count; ++i) {
            if (nodes[i].type != VFS_UNUSED &&
                nodes[i].parent == current &&
                text_equal(nodes[i].name, component)) {
                found = (int)i;
                break;
            }
        }
        if (found < 0) return -1;
        current = found;
        if (absolute_path[position] == '/') {
            if (nodes[current].type != VFS_DIRECTORY) return -1;
            ++position;
            if (!absolute_path[position]) return current;
        }
    }
    return current;
}

size_t vfs_read_binary_file(int node, uint64_t offset,
                            void *buffer, size_t length) {
    if (!buffer || node < 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE || !length)
        return 0;
    if (storage_active) {
        if (!editekfs_read_node((unsigned)node, &disk_nodes[node]))
            return 0;
        uint64_t file_size = disk_nodes[node].file_size;
        if (offset >= file_size) return 0;
        uint64_t available = file_size - offset;
        size_t amount = available < length ? (size_t)available : length;
        return editekfs_file_read((unsigned)node, offset, buffer, amount)
            ? amount : 0;
    }
    size_t file_size = ram_file_sizes[node];
    if (offset >= file_size) return 0;
    size_t available = file_size - (size_t)offset;
    size_t amount = available < length ? available : length;
    const char *source = content_storage[node];
    for (size_t i = 0; i < amount; ++i)
        ((uint8_t *)buffer)[i] = (uint8_t)source[(size_t)offset + i];
    return amount;
}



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
    ram_file_sizes[id] = type == VFS_FILE ? text_length(content) : 0u;
    if (!persist_node(id)) {
        nodes[id].type = VFS_UNUSED;
        nodes[id].content = 0;
        nodes[id].parent = -1;
        ram_file_sizes[id] = 0;
        name_storage[id][0] = 0;
        content_storage[id][0] = 0;
        if (id + 1 == node_count && id >= 7) node_count = id;
        return -1;
    }
    return (int)id;
}


size_t vfs_write_binary_file(int node, uint64_t offset,
                             const void *buffer, size_t length) {
    if (!buffer || !length || node <= 0 ||
        (size_t)node >= node_count || nodes[node].type != VFS_FILE)
        return 0;
    if (storage_active) {
        editekfs_node_t metadata;
        if (!editekfs_read_node((unsigned)node, &metadata) ||
            metadata.file_size > EDITEKFS_MAX_FILE_SIZE ||
            offset > EDITEKFS_MAX_FILE_SIZE ||
            length > EDITEKFS_MAX_FILE_SIZE - offset)
            return 0;
        uint64_t end = offset + length;
        uint64_t new_size = metadata.file_size > end
            ? metadata.file_size : end;
        if (new_size > EDITEKFS_MAX_FILE_SIZE ||
            new_size > (uint64_t)SIZE_MAX)
            return 0;
        uint8_t *contents = (uint8_t *)kmalloc((size_t)new_size);
        if (!contents) return 0;
        size_t old_size = (size_t)metadata.file_size;
        int valid = !old_size ||
            editekfs_file_read((unsigned)node, 0, contents, old_size);
        if (valid && offset > metadata.file_size)
            vfs_zero_bytes(contents + old_size,
                           (size_t)(offset - metadata.file_size));
        if (valid) {
            vfs_copy_bytes(contents + (size_t)offset,
                           (const uint8_t *)buffer, length);
            valid = editekfs_file_write((unsigned)node, contents,
                                        (size_t)new_size);
        }
        if (valid) {
            valid = editekfs_read_node((unsigned)node, &disk_nodes[node]);
            if (valid) {
                vfs_zero_bytes((uint8_t *)content_storage[node],
                               VFS_CONTENT_MAX);
                size_t preview = new_size < VFS_CONTENT_MAX - 1u
                    ? (size_t)new_size : VFS_CONTENT_MAX - 1u;
                vfs_copy_bytes((uint8_t *)content_storage[node],
                               contents, preview);
                nodes[node].content = content_storage[node];
                ram_file_sizes[node] = (size_t)new_size;
            }
        }
        kfree(contents);
        return valid ? length : 0;
    }

    size_t old_size = ram_file_sizes[node];
    if (offset > VFS_CONTENT_MAX - 1u ||
        length > (VFS_CONTENT_MAX - 1u) - (size_t)offset)
        return 0;
    size_t end = (size_t)offset + length;
    if ((size_t)offset > old_size)
        vfs_zero_bytes((uint8_t *)content_storage[node] + old_size,
                       (size_t)offset - old_size);
    vfs_copy_bytes((uint8_t *)content_storage[node] + (size_t)offset,
                   (const uint8_t *)buffer, length);
    if (end > old_size) {
        content_storage[node][end] = 0;
        ram_file_sizes[node] = end;
    }
    nodes[node].content = content_storage[node];
    return length;
}

int vfs_file_size(int node, uint64_t *size) {
    if (!size || node < 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE) return 0;
    if (storage_active) {
        editekfs_node_t metadata;
        if (!editekfs_read_node((unsigned)node, &metadata)) return 0;
        *size = metadata.file_size;
    } else {
        *size = ram_file_sizes[node];
    }
    return 1;
}

int vfs_truncate_file(int node, uint64_t new_size) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE || new_size > (uint64_t)SIZE_MAX)
        return 0;

    if (storage_active) {
        editekfs_node_t metadata;
        if (!editekfs_read_node((unsigned)node, &metadata) ||
            new_size > EDITEKFS_MAX_FILE_SIZE) return 0;
        uint64_t old_size = metadata.file_size;
        size_t retained = (size_t)(old_size < new_size ? old_size : new_size);
        size_t allocation = new_size ? (size_t)new_size : 1u;
        uint8_t *contents = (uint8_t *)kmalloc(allocation);
        if (!contents) return 0;
        int valid = !retained ||
            editekfs_file_read((unsigned)node, 0, contents, retained);
        if (valid && new_size > retained)
            vfs_zero_bytes(contents + retained, (size_t)new_size - retained);
        if (valid)
            valid = editekfs_file_write((unsigned)node, contents,
                                        (size_t)new_size);
        if (valid)
            valid = editekfs_read_node((unsigned)node, &disk_nodes[node]);
        if (valid) {
            vfs_zero_bytes((uint8_t *)content_storage[node], VFS_CONTENT_MAX);
            size_t preview = new_size < VFS_CONTENT_MAX - 1u
                ? (size_t)new_size : VFS_CONTENT_MAX - 1u;
            if (preview)
                vfs_copy_bytes((uint8_t *)content_storage[node],
                               contents, preview);
            nodes[node].content = content_storage[node];
            ram_file_sizes[node] = (size_t)new_size;
        }
        kfree(contents);
        return valid;
    }

    if (new_size > VFS_CONTENT_MAX - 1u) return 0;
    size_t old_size = ram_file_sizes[node];
    if (new_size > old_size)
        vfs_zero_bytes((uint8_t *)content_storage[node] + old_size,
                       (size_t)new_size - old_size);
    content_storage[node][(size_t)new_size] = 0;
    ram_file_sizes[node] = (size_t)new_size;
    nodes[node].content = content_storage[node];
    return 1;
}

int vfs_create_directory(int parent, const char *name) {
    return allocate_node(parent, name, VFS_DIRECTORY, 0);
}

int vfs_create_file(int parent, const char *name, const char *content) {
    int node = allocate_node(parent, name, VFS_FILE, content);
    if (node < 0) return node;
    if (storage_active && content && text_length(content) &&
        !vfs_write_file(node, content)) {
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
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE || !content) return 0;
    char old_content[VFS_CONTENT_MAX];
    size_t old_size = ram_file_sizes[node];
    text_copy(old_content, content_storage[node], sizeof(old_content));
    text_copy(content_storage[node], content, sizeof(content_storage[node]));
    ram_file_sizes[node] = text_length(content_storage[node]);
    nodes[node].content = content_storage[node];
    if (storage_active) {
        size_t length = text_length(content_storage[node]);
        if (!editekfs_file_write((unsigned)node, content_storage[node], length) ||
            !editekfs_read_node((unsigned)node, &disk_nodes[node])) {
            text_copy(content_storage[node], old_content, sizeof(old_content));
            ram_file_sizes[node] = old_size;
            nodes[node].content = content_storage[node];
            return 0;
        }
        return 1;
    }
    return 1;
}

size_t vfs_read_file(int node, char *buffer, size_t capacity) {
    if (!buffer || !capacity || node < 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE) return 0;
    size_t length = text_length(nodes[node].content);
    size_t copied = length < capacity - 1 ? length : capacity - 1;
    for (size_t i = 0; i < copied; ++i) buffer[i] = nodes[node].content[i];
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

int vfs_move_rename(int node, int new_parent, const char *new_name) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || new_parent < 0 ||
        (size_t)new_parent >= node_count ||
        nodes[new_parent].type != VFS_DIRECTORY ||
        is_descendant(new_parent, node) || !valid_name(new_name) ||
        !name_available(new_parent, new_name, node)) return 0;

    int old_parent = nodes[node].parent;
    char old_name[VFS_NAME_MAX + 1u];
    text_copy(old_name, name_storage[node], sizeof(old_name));
    nodes[node].parent = new_parent;
    text_copy(name_storage[node], new_name, sizeof(name_storage[node]));
    if (!persist_node((size_t)node)) {
        nodes[node].parent = old_parent;
        text_copy(name_storage[node], old_name, sizeof(name_storage[node]));
        return 0;
    }
    return 1;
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
        nodes[new_parent].type != VFS_DIRECTORY ||
        !valid_name(new_name) ||
        !name_available(new_parent, new_name, -1)) return -1;

    uint64_t file_size = 0;
    if (!vfs_file_size(node, &file_size) || file_size > (uint64_t)SIZE_MAX)
        return -1;
    size_t bytes = (size_t)file_size;
    uint8_t *contents = (uint8_t *)kmalloc(bytes ? bytes : 1u);
    if (!contents) return -1;
    if (bytes && vfs_read_binary_file(node, 0, contents, bytes) != bytes) {
        kfree(contents);
        return -1;
    }

    int copy = vfs_create_file(new_parent, new_name, "");
    if (copy >= 0 && bytes &&
        vfs_write_binary_file(copy, 0, contents, bytes) != bytes) {
        (void)vfs_delete(copy);
        copy = -1;
    }
    kfree(contents);
    return copy;
}

int vfs_delete(int node) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || vfs_child_count(node) != 0) return 0;
    vfs_node_t old_node = nodes[node];
    char old_name[VFS_NAME_MAX + 1], old_content[VFS_CONTENT_MAX];
    size_t old_size = ram_file_sizes[node];
    text_copy(old_name, name_storage[node], sizeof(old_name));
    text_copy(old_content, content_storage[node], sizeof(old_content));
    nodes[node].type = VFS_UNUSED;
    nodes[node].content = 0;
    nodes[node].parent = -1;
    ram_file_sizes[node] = 0;
    name_storage[node][0] = 0;
    content_storage[node][0] = 0;
    if (!persist_node((size_t)node)) {
        nodes[node] = old_node;
        text_copy(name_storage[node], old_name, sizeof(old_name));
        text_copy(content_storage[node], old_content, sizeof(old_content));
        nodes[node].name = name_storage[node];
        ram_file_sizes[node] = old_size;
        nodes[node].content = old_node.type == VFS_FILE ? content_storage[node] : 0;
        return 0;
    }
    return 1;
}
