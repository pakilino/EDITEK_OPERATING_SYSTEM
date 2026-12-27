#include "editekfs.h"
#include <stdint.h>

#define FS_SUPER_LBA 1u
#define FS_NODE_LBA  2u
#define FS_VERSION   1u
#define FS_SUPER_MAGIC "EDITEKFS"
#define FS_NODE_MAGIC 0x45444E31u

typedef struct __attribute__((packed)) {
    uint8_t magic[8];
    uint32_t version;
    uint32_t node_count;
    uint64_t device_sectors;
    uint8_t reserved[488];
} fs_super_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t type;
    int16_t parent;
    char name[EDITEKFS_NAME_MAX + 1u];
    char content[EDITEKFS_CONTENT_MAX];
    uint32_t checksum;
    uint8_t reserved[512u - 4u - 1u - 2u -
                     (EDITEKFS_NAME_MAX + 1u) -
                     EDITEKFS_CONTENT_MAX - 4u];
} fs_node_sector_t;

_Static_assert(sizeof(fs_super_t) == 512u, "EDITEKFS superblock must be one sector");
_Static_assert(sizeof(fs_node_sector_t) == 512u, "EDITEKFS node must be one sector");

static block_device_t *mounted_device;

static void bytes_zero(void *ptr, size_t count) {
    uint8_t *p = (uint8_t *)ptr;
    for (size_t i = 0; i < count; ++i) p[i] = 0;
}
static void bytes_copy(void *dst, const void *src, size_t count) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < count; ++i) d[i] = s[i];
}
static int bytes_equal(const void *a, const void *b, size_t count) {
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    for (size_t i = 0; i < count; ++i) if (x[i] != y[i]) return 0;
    return 1;
}
static uint32_t checksum(const fs_node_sector_t *node) {
    const uint8_t *p = (const uint8_t *)node;
    uint32_t h = 2166136261u;
    const size_t end = sizeof(*node) - sizeof(node->checksum) -
                       sizeof(node->reserved);
    for (size_t i = 0; i < end; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}
static int valid_text(const char *s, size_t cap) {
    for (size_t i = 0; i < cap; ++i) if (s[i] == 0) return 1;
    return 0;
}

int editekfs_format(block_device_t *device) {
    mounted_device = 0;
    if (!device || device->sector_count < FS_NODE_LBA + EDITEKFS_MAX_NODES ||
        !device->write || !device->flush) return 0;
    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    bytes_zero(sector, sizeof(sector));
    fs_super_t *super = (fs_super_t *)sector;
    bytes_copy(super->magic, FS_SUPER_MAGIC, 8);
    super->version = FS_VERSION;
    super->node_count = EDITEKFS_MAX_NODES;
    super->device_sectors = device->sector_count;
    if (!blockdev_write(device, FS_SUPER_LBA, 1, sector)) return 0;
    bytes_zero(sector, sizeof(sector));
    for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i)
        if (!blockdev_write(device, FS_NODE_LBA + i, 1, sector)) return 0;
    if (!blockdev_flush(device)) return 0;
    mounted_device = device;
    return 1;
}

int editekfs_install(block_device_t *device) {
    editekfs_node_t node;
    if (!editekfs_format(device)) return 0;

    bytes_zero(&node, sizeof(node));
    node.type = 1u; node.parent = -1;
    bytes_copy(node.name, "EDITEK", sizeof("EDITEK"));
    if (!editekfs_write_node(0, &node)) return 0;

    bytes_zero(&node, sizeof(node));
    node.type = 1u; node.parent = 0;
    bytes_copy(node.name, "DOCUMENTS", sizeof("DOCUMENTS"));
    if (!editekfs_write_node(1, &node)) return 0;

    bytes_zero(&node, sizeof(node));
    node.type = 2u; node.parent = 1;
    bytes_copy(node.name, "WELCOME.TXT", sizeof("WELCOME.TXT"));
    bytes_copy(node.content, "WELCOME TO EDITEK OS.", sizeof("WELCOME TO EDITEK OS."));
    if (!editekfs_write_node(2, &node)) return 0;

    bytes_zero(&node, sizeof(node));
    node.type = 1u; node.parent = 0;
    bytes_copy(node.name, "SYSTEM", sizeof("SYSTEM"));
    if (!editekfs_write_node(3, &node)) return 0;

    bytes_zero(&node, sizeof(node));
    node.type = 2u; node.parent = 3;
    bytes_copy(node.name, "README.TXT", sizeof("README.TXT"));
    bytes_copy(node.content, "EDITEK OS SYSTEM FILES.", sizeof("EDITEK OS SYSTEM FILES."));
    if (!editekfs_write_node(4, &node)) return 0;

    bytes_zero(&node, sizeof(node));
    node.type = 1u; node.parent = 0;
    bytes_copy(node.name, "PICTURES", sizeof("PICTURES"));
    if (!editekfs_write_node(5, &node)) return 0;

    bytes_zero(&node, sizeof(node));
    node.type = 2u; node.parent = 5;
    bytes_copy(node.name, "SAMPLE.TXT", sizeof("SAMPLE.TXT"));
    bytes_copy(node.content, "EDITEK FILE STORAGE IS READY.", sizeof("EDITEK FILE STORAGE IS READY."));
    if (!editekfs_write_node(6, &node)) return 0;
    return 1;
}

int editekfs_mount(block_device_t *device) {
    mounted_device = 0;
    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!device || device->sector_count < FS_NODE_LBA + EDITEKFS_MAX_NODES ||
        !blockdev_read(device, FS_SUPER_LBA, 1, sector)) return 0;
    const fs_super_t *super = (const fs_super_t *)sector;
    if (!bytes_equal(super->magic, FS_SUPER_MAGIC, 8) ||
        super->version != FS_VERSION ||
        super->node_count != EDITEKFS_MAX_NODES ||
        super->device_sectors > device->sector_count ||
        super->device_sectors < FS_NODE_LBA + EDITEKFS_MAX_NODES) return 0;
    mounted_device = device;
    return 1;
}

int editekfs_read_node(unsigned node, editekfs_node_t *out) {
    fs_node_sector_t sector __attribute__((aligned(2)));
    if (!mounted_device || !out || node >= EDITEKFS_MAX_NODES ||
        !blockdev_read(mounted_device, FS_NODE_LBA + node, 1, &sector)) return 0;
    if (sector.magic == 0) {
        bytes_zero(out, sizeof(*out));
        return 1;
    }
    if (sector.magic != FS_NODE_MAGIC ||
        (sector.type != 1u && sector.type != 2u) ||
        sector.parent < -1 || sector.parent >= (int16_t)EDITEKFS_MAX_NODES ||
        sector.name[0] == 0 ||
        !valid_text(sector.name, sizeof(sector.name)) ||
        !valid_text(sector.content, sizeof(sector.content)) ||
        sector.checksum != checksum(&sector)) return 0;
    out->type = sector.type;
    out->parent = sector.parent;
    bytes_copy(out->name, sector.name, sizeof(out->name));
    bytes_copy(out->content, sector.content, sizeof(out->content));
    return 1;
}

int editekfs_write_node(unsigned node, const editekfs_node_t *value) {
    fs_node_sector_t sector __attribute__((aligned(2)));
    if (!mounted_device || !value || node >= EDITEKFS_MAX_NODES ||
        value->type > 2u ||
        (value->type && (value->parent < -1 ||
         value->parent >= (int16_t)EDITEKFS_MAX_NODES || value->name[0] == 0)) ||
        !valid_text(value->name, sizeof(value->name)) ||
        !valid_text(value->content, sizeof(value->content))) return 0;
    bytes_zero(&sector, sizeof(sector));
    if (value->type) {
        sector.magic = FS_NODE_MAGIC;
        sector.type = value->type;
        sector.parent = value->parent;
        bytes_copy(sector.name, value->name, sizeof(sector.name));
        bytes_copy(sector.content, value->content, sizeof(sector.content));
        sector.checksum = checksum(&sector);
    }
    if (!blockdev_write(mounted_device, FS_NODE_LBA + node, 1, &sector))
        return 0;
    return blockdev_flush(mounted_device);
}

int editekfs_is_mounted(void) { return mounted_device != 0; }
