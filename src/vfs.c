#include "vfs.h"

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

const vfs_node_t *vfs_get(int node) {
    if (node < 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED) return 0;
    return &nodes[node];
}

static int allocate_node(int parent, const char *name, vfs_type_t type,
                         const char *content) {
    if (parent < 0 || (size_t)parent >= node_count ||
        nodes[parent].type != VFS_DIRECTORY || !valid_name(name) ||
        !name_available(parent, name, -1) || node_count >= VFS_MAX_NODES)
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
    return (int)id;
}

int vfs_create_directory(int parent, const char *name) {
    return allocate_node(parent, name, VFS_DIRECTORY, 0);
}

int vfs_create_file(int parent, const char *name, const char *content) {
    return allocate_node(parent, name, VFS_FILE, content);
}

int vfs_rename(int node, const char *name) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || !valid_name(name) ||
        !name_available(nodes[node].parent, name, node)) return 0;
    text_copy(name_storage[node], name, sizeof(name_storage[node]));
    return 1;
}

int vfs_write_file(int node, const char *content) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE || !content) return 0;
    text_copy(content_storage[node], content, sizeof(content_storage[node]));
    nodes[node].content = content_storage[node];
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

int vfs_move(int node, int new_parent) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || new_parent < 0 ||
        (size_t)new_parent >= node_count ||
        nodes[new_parent].type != VFS_DIRECTORY ||
        is_descendant(new_parent, node) ||
        !name_available(new_parent, nodes[node].name, node)) return 0;
    nodes[node].parent = new_parent;
    return 1;
}

int vfs_copy_file(int node, int new_parent, const char *new_name) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type != VFS_FILE || new_parent < 0 ||
        (size_t)new_parent >= node_count ||
        nodes[new_parent].type != VFS_DIRECTORY) return -1;
    return vfs_create_file(new_parent, new_name, nodes[node].content);
}

int vfs_delete(int node) {
    if (node <= 0 || (size_t)node >= node_count ||
        nodes[node].type == VFS_UNUSED || vfs_child_count(node) != 0) return 0;
    nodes[node].type = VFS_UNUSED;
    nodes[node].content = 0;
    nodes[node].parent = -1;
    name_storage[node][0] = 0;
    content_storage[node][0] = 0;
    return 1;
}
