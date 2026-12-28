#include "editekfs.h"
#include <stddef.h>
#include <stdint.h>

#define FS_SUPER_LBA 1u
#define FS_NODE_LBA 2u
#define FS_DATA_LBA (FS_NODE_LBA + EDITEKFS_MAX_NODES)
#define FS_VERSION 1u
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
    uint32_t checksum; /* Keep the v1 checksum offset for disk compatibility. */
    uint64_t file_size;
    uint64_t data_lba;
    uint32_t data_sectors;
    uint32_t extent_checksum;
    uint8_t reserved[512u - 4u - 1u - 2u -
                     (EDITEKFS_NAME_MAX + 1u) -
                     EDITEKFS_CONTENT_MAX - 4u - 8u - 8u - 4u - 4u];
} fs_node_sector_t;

_Static_assert(sizeof(fs_super_t) == 512u, "EDITEKFS superblock must be one sector");
_Static_assert(sizeof(fs_node_sector_t) == 512u, "EDITEKFS node must be one sector");
_Static_assert(offsetof(fs_node_sector_t, checksum) == 192u,
               "EDITEKFS v1 checksum offset must remain stable");

static block_device_t *mounted_device;
static uint64_t mounted_sector_count;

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
static size_t text_length(const char *s) {
    size_t n = 0;
    while (n < EDITEKFS_CONTENT_MAX && s[n]) ++n;
    return n;
}
static int valid_text(const char *s, size_t cap) {
    for (size_t i = 0; i < cap; ++i) if (s[i] == 0) return 1;
    return 0;
}
static uint32_t hash_bytes(const uint8_t *bytes, size_t length) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < length; ++i) {
        h ^= bytes[i];
        h *= 16777619u;
    }
    return h;
}
static uint32_t checksum(const fs_node_sector_t *node) {
    return hash_bytes((const uint8_t *)node,
                      offsetof(fs_node_sector_t, checksum));
}
static uint32_t extent_checksum(const fs_node_sector_t *node) {
    return hash_bytes((const uint8_t *)&node->file_size,
                      sizeof(node->file_size) + sizeof(node->data_lba) +
                      sizeof(node->data_sectors));
}
static uint32_t sectors_for_size(uint64_t size) {
    return (uint32_t)(size / BLOCKDEV_SECTOR_SIZE +
                      (size % BLOCKDEV_SECTOR_SIZE != 0));
}

int editekfs_format(block_device_t *device) {
    mounted_device = 0;
    mounted_sector_count = 0;
    if (!device || device->sector_count <= FS_DATA_LBA ||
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
    mounted_sector_count = device->sector_count;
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

int editekfs_read_node(unsigned node, editekfs_node_t *out) {
    fs_node_sector_t sector __attribute__((aligned(2)));
    if (!mounted_device || !out || node >= EDITEKFS_MAX_NODES ||
        !blockdev_read(mounted_device, FS_NODE_LBA + node, 1, &sector))
        return 0;
    if (sector.magic == 0) {
        bytes_zero(out, sizeof(*out));
        return 1;
    }
    if (sector.magic != FS_NODE_MAGIC ||
        (sector.type != 1u && sector.type != 2u) ||
        sector.parent < -1 ||
        sector.parent >= (int16_t)EDITEKFS_MAX_NODES ||
        sector.name[0] == 0 ||
        !valid_text(sector.name, sizeof(sector.name)) ||
        !valid_text(sector.content, sizeof(sector.content)) ||
        sector.checksum != checksum(&sector))
        return 0;

    if (sector.type == 1u) {
        if (sector.file_size || sector.data_lba || sector.data_sectors ||
            sector.extent_checksum) return 0;
    } else if (!sector.data_lba) {
        if (sector.data_sectors || sector.extent_checksum ||
            sector.file_size > EDITEKFS_CONTENT_MAX - 1u)
            return 0;
    } else {
        if (!sector.file_size || sector.file_size > EDITEKFS_MAX_FILE_SIZE ||
            !sector.data_sectors ||
            sectors_for_size(sector.file_size) > sector.data_sectors ||
            sector.data_lba < FS_DATA_LBA ||
            sector.data_lba > mounted_sector_count ||
            sector.data_sectors > mounted_sector_count - sector.data_lba ||
            sector.extent_checksum != extent_checksum(&sector))
            return 0;
    }

    out->type = sector.type;
    out->parent = sector.parent;
    bytes_copy(out->name, sector.name, sizeof(out->name));
    bytes_copy(out->content, sector.content, sizeof(out->content));
    out->file_size = sector.file_size;
    if (sector.type == 2u && !out->file_size)
        out->file_size = text_length(sector.content);
    out->data_lba = sector.data_lba;
    out->data_sectors = sector.data_sectors;
    return 1;
}

int editekfs_write_node(unsigned node, const editekfs_node_t *value) {
    fs_node_sector_t sector __attribute__((aligned(2)));
    if (!mounted_device || !value || node >= EDITEKFS_MAX_NODES ||
        value->type > 2u ||
        (value->type &&
         (value->parent < -1 ||
          value->parent >= (int16_t)EDITEKFS_MAX_NODES ||
          value->name[0] == 0)) ||
        !valid_text(value->name, sizeof(value->name)) ||
        !valid_text(value->content, sizeof(value->content)))
        return 0;

    bytes_zero(&sector, sizeof(sector));
    if (value->type) {
        sector.magic = FS_NODE_MAGIC;
        sector.type = value->type;
        sector.parent = value->parent;
        bytes_copy(sector.name, value->name, sizeof(sector.name));
        bytes_copy(sector.content, value->content, sizeof(sector.content));

        if (value->type == 1u) {
            if (value->file_size || value->data_lba || value->data_sectors)
                return 0;
        } else if (value->data_lba) {
            if (!value->file_size ||
                value->file_size > EDITEKFS_MAX_FILE_SIZE ||
                !value->data_sectors ||
                sectors_for_size(value->file_size) > value->data_sectors ||
                value->data_lba < FS_DATA_LBA ||
                value->data_lba > mounted_sector_count ||
                value->data_sectors > mounted_sector_count - value->data_lba)
                return 0;
            sector.file_size = value->file_size;
            sector.data_lba = value->data_lba;
            sector.data_sectors = value->data_sectors;
            sector.extent_checksum = extent_checksum(&sector);
        } else {
            uint64_t inline_size = value->file_size
                ? value->file_size : text_length(value->content);
            if (value->data_sectors ||
                inline_size > EDITEKFS_CONTENT_MAX - 1u)
                return 0;
            sector.file_size = inline_size;
        }
        sector.checksum = checksum(&sector);
    }
    if (!blockdev_write(mounted_device, FS_NODE_LBA + node, 1, &sector))
        return 0;
    return blockdev_flush(mounted_device);
}

static int find_free_extent(uint32_t needed, uint64_t *start_out) {
    if (!mounted_device || !needed || !start_out) return 0;
    uint64_t candidate = FS_DATA_LBA;
    while (candidate <= mounted_sector_count &&
           needed <= mounted_sector_count - candidate) {
        uint64_t next_candidate = candidate;
        int conflict = 0;
        for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i) {
            editekfs_node_t node;
            if (!editekfs_read_node(i, &node)) return 0;
            if (!node.data_lba) continue;
            uint64_t end = node.data_lba + node.data_sectors;
            uint64_t candidate_end = candidate + needed;
            if (candidate < end && node.data_lba < candidate_end) {
                conflict = 1;
                if (end > next_candidate) next_candidate = end;
            }
        }
        if (!conflict) {
            *start_out = candidate;
            return 1;
        }
        if (next_candidate <= candidate) return 0;
        candidate = next_candidate;
    }
    return 0;
}

int editekfs_file_write(unsigned node_index, const void *buffer, size_t length) {
    editekfs_node_t node;
    if (!mounted_device || node_index >= EDITEKFS_MAX_NODES ||
        (length && !buffer) || length > EDITEKFS_MAX_FILE_SIZE ||
        !editekfs_read_node(node_index, &node) || node.type != 2u)
        return 0;

    bytes_zero(node.content, sizeof(node.content));
    size_t preview = length < EDITEKFS_CONTENT_MAX - 1u
        ? length : EDITEKFS_CONTENT_MAX - 1u;
    if (preview) bytes_copy(node.content, buffer, preview);
    node.content[preview] = 0;
    node.file_size = length;
    node.data_lba = 0;
    node.data_sectors = 0;

    if (length <= EDITEKFS_CONTENT_MAX - 1u)
        return editekfs_write_node(node_index, &node);

    uint32_t sectors = sectors_for_size(length);
    uint64_t start = 0;
    if (!find_free_extent(sectors, &start)) return 0;

    const uint8_t *input = (const uint8_t *)buffer;
    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    size_t copied = 0;
    for (uint32_t i = 0; i < sectors; ++i) {
        bytes_zero(sector, sizeof(sector));
        size_t chunk = length - copied;
        if (chunk > sizeof(sector)) chunk = sizeof(sector);
        bytes_copy(sector, input + copied, chunk);
        if (!blockdev_write(mounted_device, start + i, 1, sector))
            return 0;
        copied += chunk;
    }
    if (!blockdev_flush(mounted_device)) return 0;

    node.file_size = length;
    node.data_lba = start;
    node.data_sectors = sectors;
    return editekfs_write_node(node_index, &node);
}

int editekfs_file_read(unsigned node_index, uint64_t offset,
                       void *buffer, size_t length) {
    editekfs_node_t node;
    if (!mounted_device || node_index >= EDITEKFS_MAX_NODES ||
        (length && !buffer) || !editekfs_read_node(node_index, &node) ||
        node.type != 2u || offset > node.file_size ||
        (uint64_t)length > node.file_size - offset)
        return 0;
    if (!length) return 1;

    if (!node.data_lba) {
        if (offset > EDITEKFS_CONTENT_MAX - 1u ||
            length > EDITEKFS_CONTENT_MAX - 1u - (size_t)offset)
            return 0;
        bytes_copy(buffer, node.content + (size_t)offset, length);
        return 1;
    }

    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t *output = (uint8_t *)buffer;
    size_t copied = 0;
    while (copied < length) {
        uint64_t absolute = offset + copied;
        uint64_t sector_index = absolute / BLOCKDEV_SECTOR_SIZE;
        size_t in_sector = (size_t)(absolute % BLOCKDEV_SECTOR_SIZE);
        size_t chunk = BLOCKDEV_SECTOR_SIZE - in_sector;
        if (chunk > length - copied) chunk = length - copied;
        if (sector_index >= node.data_sectors ||
            !blockdev_read(mounted_device, node.data_lba + sector_index,
                           1, sector))
            return 0;
        bytes_copy(output + copied, sector + in_sector, chunk);
        copied += chunk;
    }
    return 1;
}

int editekfs_mount(block_device_t *device) {
    mounted_device = 0;
    mounted_sector_count = 0;
    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!device || device->sector_count <= FS_DATA_LBA ||
        !blockdev_read(device, FS_SUPER_LBA, 1, sector))
        return 0;
    const fs_super_t *super = (const fs_super_t *)sector;
    if (!bytes_equal(super->magic, FS_SUPER_MAGIC, 8) ||
        super->version != FS_VERSION ||
        super->node_count != EDITEKFS_MAX_NODES ||
        super->device_sectors > device->sector_count ||
        super->device_sectors <= FS_DATA_LBA)
        return 0;

    mounted_device = device;
    mounted_sector_count = super->device_sectors;
    for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i) {
        editekfs_node_t a;
        if (!editekfs_read_node(i, &a)) {
            mounted_device = 0;
            mounted_sector_count = 0;
            return 0;
        }
        if (!a.data_lba) continue;
        uint64_t a_end = a.data_lba + a.data_sectors;
        for (unsigned j = 0; j < i; ++j) {
            editekfs_node_t b;
            if (!editekfs_read_node(j, &b)) {
                mounted_device = 0;
                mounted_sector_count = 0;
                return 0;
            }
            if (!b.data_lba) continue;
            uint64_t b_end = b.data_lba + b.data_sectors;
            if (a.data_lba < b_end && b.data_lba < a_end) {
                mounted_device = 0;
                mounted_sector_count = 0;
                return 0;
            }
        }
    }
    return 1;
}

block_device_t *editekfs_get_device(void) { return mounted_device; }

int editekfs_is_mounted(void) { return mounted_device != 0; }
