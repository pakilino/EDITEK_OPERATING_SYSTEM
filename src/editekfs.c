#include "editekfs.h"
#include <stdint.h>
#include <stddef.h>

#define FS_SUPER_LBA 1u
#define FS_NODE_LBA  2u
#define FS_DATA_LBA  (FS_NODE_LBA + EDITEKFS_MAX_NODES)
#define FS_SUPER_MAGIC "EDITEKFS"
#define FS_NODE_MAGIC 0x45444E32u

typedef struct __attribute__((packed)) {
    uint8_t magic[8];
    uint32_t version;
    uint32_t node_count;
    uint64_t device_sectors;
    uint64_t data_start_lba;
    uint64_t data_sector_count;
    uint8_t reserved[472];
} fs_super_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint8_t type;
    int16_t parent;
    char name[EDITEKFS_NAME_MAX + 1u];
    uint64_t file_size;
    uint64_t data_lba;
    uint32_t data_sectors;
    uint8_t content[EDITEKFS_CONTENT_MAX];
    uint32_t checksum;
    uint32_t data_checksum;
    uint32_t data_checksum_magic;
    uint8_t reserved[512u - 4u - 1u - 2u -
                     (EDITEKFS_NAME_MAX + 1u) - 8u - 8u - 4u -
                     EDITEKFS_CONTENT_MAX - 12u];
} fs_node_sector_t;

typedef struct __attribute__((packed)) {
    uint8_t magic[8];
    uint32_t version;
    uint32_t node_count;
    uint64_t device_sectors;
    uint8_t reserved[488];
} fs_v1_super_t;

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
} fs_v1_node_sector_t;

static fs_v1_node_sector_t migration_nodes[EDITEKFS_MAX_NODES]
    __attribute__((aligned(2)));

_Static_assert(sizeof(fs_super_t) == 512u, "EDITEKFS superblock must be one sector");
_Static_assert(sizeof(fs_node_sector_t) == 512u, "EDITEKFS node must be one sector");

static block_device_t *mounted_device;
static fs_super_t mounted_super;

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
static size_t bounded_text_length(const char *s, size_t capacity) {
    size_t i = 0;
    while (i < capacity && s[i]) ++i;
    return i;
}
static int valid_text(const char *s, size_t cap) {
    for (size_t i = 0; i < cap; ++i) if (s[i] == 0) return 1;
    return 0;
}
static uint32_t checksum_bytes(uint32_t hash,
                                  const uint8_t *bytes, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}

static int valid_node_name(const char *name) {
    if (!name || !name[0]) return 0;
    size_t length = bounded_text_length(name, EDITEKFS_NAME_MAX + 1u);
    if (!length || length > EDITEKFS_NAME_MAX ||
        (length == 1u && name[0] == '.') ||
        (length == 2u && name[0] == '.' && name[1] == '.'))
        return 0;
    for (size_t i = 0; i < length; ++i)
        if ((unsigned char)name[i] < 0x20u ||
            (unsigned char)name[i] == 0x7Fu ||
            name[i] == '/' || name[i] == '\\')
            return 0;
    return 1;
}
static uint32_t file_data_checksum(const void *data, size_t size) {
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t hash = 2166136261u;
    if (!bytes && size) return 0;
    return checksum_bytes(hash, bytes, size);
}

static uint32_t checksum(const fs_node_sector_t *node) {
    const uint8_t *p = (const uint8_t *)node;
    uint32_t hash = checksum_bytes(2166136261u, p,
                                   offsetof(fs_node_sector_t, checksum));
    /* Zero marker means an older v2 node without payload-integrity metadata. */
    if (node->data_checksum_magic == EDITEKFS_DATA_CHECKSUM_MAGIC) {
        hash = checksum_bytes(hash, (const uint8_t *)&node->data_checksum,
                              sizeof(node->data_checksum));
        hash = checksum_bytes(hash,
                              (const uint8_t *)&node->data_checksum_magic,
                              sizeof(node->data_checksum_magic));
    }
    return hash;
}
static int extent_in_data_area(uint64_t lba, uint32_t sectors) {
    if (!sectors || lba < mounted_super.data_start_lba) return 0;
    if (lba > UINT64_MAX - sectors) return 0;
    uint64_t end = lba + sectors;
    uint64_t data_end = mounted_super.data_start_lba +
                        mounted_super.data_sector_count;
    return end <= data_end;
}
static int extents_overlap(uint64_t a_lba, uint32_t a_count,
                           uint64_t b_lba, uint32_t b_count) {
    if (!a_count || !b_count) return 0;
    uint64_t a_end = a_lba + a_count;
    uint64_t b_end = b_lba + b_count;
    return a_lba < b_end && b_lba < a_end;
}

/* A mounted volume must describe one rooted, acyclic directory tree. */
static int validate_node_tree(void) {
    uint8_t types[EDITEKFS_MAX_NODES] = {0};
    int16_t parents[EDITEKFS_MAX_NODES];
    char names[EDITEKFS_MAX_NODES][EDITEKFS_NAME_MAX + 1u];

    for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i) {
        editekfs_node_t node;
        if (!editekfs_read_node(i, &node)) return 0;
        if (node.type && !valid_node_name(node.name)) return 0;
        types[i] = node.type;
        parents[i] = node.parent;
        bytes_copy(names[i], node.name, sizeof(names[i]));
    }

    if (types[0] != 1u || parents[0] != -1) return 0;

    for (unsigned i = 1; i < EDITEKFS_MAX_NODES; ++i) {
        if (!types[i]) continue;
        if (parents[i] < 0 ||
            parents[i] >= (int16_t)EDITEKFS_MAX_NODES ||
            types[(unsigned)parents[i]] != 1u)
            return 0;

        size_t name_length = bounded_text_length(names[i], sizeof(names[i]));
        for (unsigned j = 1; j < i; ++j) {
            if (!types[j] || parents[j] != parents[i]) continue;
            size_t other_length = bounded_text_length(names[j], sizeof(names[j]));
            if (name_length == other_length &&
                bytes_equal(names[i], names[j], name_length))
                return 0;
        }

        int current = parents[i];
        unsigned depth = 0;
        while (current != 0) {
            if (current < 0 ||
                current >= (int)EDITEKFS_MAX_NODES ||
                depth++ >= EDITEKFS_MAX_NODES ||
                types[(unsigned)current] != 1u)
                return 0;
            current = parents[(unsigned)current];
        }
    }
    return 1;
}

int editekfs_format(block_device_t *device) {
    mounted_device = 0;
    bytes_zero(&mounted_super, sizeof(mounted_super));
    if (!device || device->sector_count < (uint64_t)FS_DATA_LBA + 1u ||
        !device->write || !device->flush) return 0;

    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t super_sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    bytes_zero(sector, sizeof(sector));

    /* Invalidate the old superblock before clearing node sectors. This makes
       an interrupted format fail closed instead of exposing a mixed tree. */
    if (!blockdev_write(device, FS_SUPER_LBA, 1, sector) ||
        !blockdev_flush(device))
        return 0;

    for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i)
        if (!blockdev_write(device, FS_NODE_LBA + i, 1, sector)) return 0;
    if (!blockdev_flush(device)) return 0;

    fs_super_t *super = (fs_super_t *)super_sector;
    bytes_zero(super_sector, sizeof(super_sector));
    bytes_copy(super->magic, FS_SUPER_MAGIC, 8);
    super->version = EDITEKFS_VERSION;
    super->node_count = EDITEKFS_MAX_NODES;
    super->device_sectors = device->sector_count;
    super->data_start_lba = FS_DATA_LBA;
    super->data_sector_count = device->sector_count - FS_DATA_LBA;

    /* The superblock is the format commit record and is written last. */
    if (!blockdev_write(device, FS_SUPER_LBA, 1, super_sector) ||
        !blockdev_flush(device)) {
        bytes_zero(sector, sizeof(sector));
        (void)blockdev_write(device, FS_SUPER_LBA, 1, sector);
        (void)blockdev_flush(device);
        return 0;
    }
    bytes_copy(&mounted_super, super, sizeof(mounted_super));
    mounted_device = device;
    return 1;
}

int editekfs_install(block_device_t *device) {
    editekfs_node_t node;
    if (!editekfs_format(device)) return 0;

    bytes_zero(&node, sizeof(node));
    node.type = 1u; node.parent = -1;
    bytes_copy(node.name, "EDITEK", sizeof("EDITEK"));
    if (!editekfs_write_node(0, &node)) goto install_failed;

    bytes_zero(&node, sizeof(node));
    node.type = 1u; node.parent = 0;
    bytes_copy(node.name, "DOCUMENTS", sizeof("DOCUMENTS"));
    if (!editekfs_write_node(1, &node)) goto install_failed;

    bytes_zero(&node, sizeof(node));
    node.type = 2u; node.parent = 1;
    bytes_copy(node.name, "WELCOME.TXT", sizeof("WELCOME.TXT"));
    bytes_copy(node.content, "WELCOME TO EDITEK OS.", sizeof("WELCOME TO EDITEK OS."));
    if (!editekfs_write_node(2, &node)) goto install_failed;

    bytes_zero(&node, sizeof(node));
    node.type = 1u; node.parent = 0;
    bytes_copy(node.name, "SYSTEM", sizeof("SYSTEM"));
    if (!editekfs_write_node(3, &node)) goto install_failed;

    bytes_zero(&node, sizeof(node));
    node.type = 2u; node.parent = 3;
    bytes_copy(node.name, "README.TXT", sizeof("README.TXT"));
    bytes_copy(node.content, "EDITEK OS SYSTEM FILES.", sizeof("EDITEK OS SYSTEM FILES."));
    if (!editekfs_write_node(4, &node)) goto install_failed;

    bytes_zero(&node, sizeof(node));
    node.type = 1u; node.parent = 0;
    bytes_copy(node.name, "PICTURES", sizeof("PICTURES"));
    if (!editekfs_write_node(5, &node)) goto install_failed;

    bytes_zero(&node, sizeof(node));
    node.type = 2u; node.parent = 5;
    bytes_copy(node.name, "SAMPLE.TXT", sizeof("SAMPLE.TXT"));
    bytes_copy(node.content, "EDITEK FILE STORAGE IS READY.", sizeof("EDITEK FILE STORAGE IS READY."));
    if (!editekfs_write_node(6, &node)) goto install_failed;
    return 1;

install_failed:
    /* Do not leave a partially populated starter tree mountable. */
    {
        uint8_t invalid[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
        bytes_zero(invalid, sizeof(invalid));
        (void)blockdev_write(device, FS_SUPER_LBA, 1u, invalid);
        (void)blockdev_flush(device);
        mounted_device = 0;
        bytes_zero(&mounted_super, sizeof(mounted_super));
    }
    return 0;
}

int editekfs_read_node(unsigned node, editekfs_node_t *out) {
    fs_node_sector_t sector __attribute__((aligned(2)));
    if (!mounted_device || !out || node >= EDITEKFS_MAX_NODES ||
        !blockdev_read(mounted_device, FS_NODE_LBA + node, 1, &sector)) return 0;
    if (sector.magic == 0) {
        /* Free v2 node slots are fully zeroed. A damaged live-node magic
           must not silently turn its data extent into reusable free space. */
        const uint8_t *raw = (const uint8_t *)&sector;
        for (size_t i = 0; i < sizeof(sector); ++i)
            if (raw[i]) return 0;
        bytes_zero(out, sizeof(*out));
        return 1;
    }
    if (sector.magic != FS_NODE_MAGIC ||
        (sector.type != 1u && sector.type != 2u) ||
        sector.parent < -1 || sector.parent >= (int16_t)EDITEKFS_MAX_NODES ||
        sector.name[0] == 0 ||
        !valid_text(sector.name, sizeof(sector.name)) ||
        (sector.data_checksum_magic != 0 &&
         sector.data_checksum_magic != EDITEKFS_DATA_CHECKSUM_MAGIC) ||
        sector.checksum != checksum(&sector)) return 0;

    if (sector.type == 1u) {
        if (sector.file_size || sector.data_lba || sector.data_sectors ||
            sector.data_checksum || sector.data_checksum_magic) return 0;
    } else if (sector.file_size <= EDITEKFS_CONTENT_MAX) {
        if (sector.data_lba || sector.data_sectors) return 0;
    } else {
        if (sector.file_size > UINT64_MAX - (BLOCKDEV_SECTOR_SIZE - 1u))
            return 0;
        uint64_t required = (sector.file_size + BLOCKDEV_SECTOR_SIZE - 1u) /
                            BLOCKDEV_SECTOR_SIZE;
        if (required > UINT32_MAX || sector.data_sectors < required ||
            !extent_in_data_area(sector.data_lba, sector.data_sectors)) return 0;
    }

    out->type = sector.type;
    out->parent = sector.parent;
    bytes_copy(out->name, sector.name, sizeof(out->name));
    bytes_copy(out->content, sector.content, sizeof(out->content));
    out->file_size = sector.file_size;
    out->data_lba = sector.data_lba;
    out->data_sectors = sector.data_sectors;
    out->data_checksum = sector.data_checksum;
    out->data_checksum_magic = sector.data_checksum_magic;
    return 1;
}

int editekfs_write_node(unsigned node, const editekfs_node_t *value) {
    fs_node_sector_t sector __attribute__((aligned(2)));
    if (!mounted_device || !value || node >= EDITEKFS_MAX_NODES ||
        value->type > 2u ||
        (value->type && (value->parent < -1 ||
         value->parent >= (int16_t)EDITEKFS_MAX_NODES ||
         !valid_node_name(value->name))) ||
        !valid_text(value->name, sizeof(value->name))) return 0;

    editekfs_node_t normalized;
    bytes_copy(&normalized, value, sizeof(normalized));
    if (normalized.type == 2u && normalized.file_size == 0 &&
        normalized.content[0] != 0)
        normalized.file_size = bounded_text_length(normalized.content,
                                                     sizeof(normalized.content));
    if (normalized.type == 1u &&
        (normalized.file_size || normalized.data_lba || normalized.data_sectors ||
         normalized.data_checksum || normalized.data_checksum_magic))
        return 0;
    if (normalized.type == 2u) {
        if (normalized.file_size <= EDITEKFS_CONTENT_MAX) {
            if (normalized.data_lba || normalized.data_sectors) return 0;
            normalized.data_checksum =
                file_data_checksum(normalized.content, (size_t)normalized.file_size);
            normalized.data_checksum_magic = EDITEKFS_DATA_CHECKSUM_MAGIC;
        } else {
            if (normalized.data_checksum_magic != 0 &&
                normalized.data_checksum_magic != EDITEKFS_DATA_CHECKSUM_MAGIC)
                return 0;
            if (normalized.file_size > UINT64_MAX - (BLOCKDEV_SECTOR_SIZE - 1u))
                return 0;
            uint64_t required = (normalized.file_size + BLOCKDEV_SECTOR_SIZE - 1u) /
                                BLOCKDEV_SECTOR_SIZE;
            if (required > UINT32_MAX || normalized.data_sectors < required ||
                !extent_in_data_area(normalized.data_lba,
                                     normalized.data_sectors)) return 0;
        }
    }

    if (normalized.type == 2u && normalized.data_sectors) {
        for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i) {
            if (i == node) continue;
            editekfs_node_t other;
            if (!editekfs_read_node(i, &other)) return 0;
            if (other.type == 2u && other.data_sectors &&
                extents_overlap(normalized.data_lba, normalized.data_sectors,
                                other.data_lba, other.data_sectors)) return 0;
        }
    }

    bytes_zero(&sector, sizeof(sector));
    if (normalized.type) {
        sector.magic = FS_NODE_MAGIC;
        sector.type = normalized.type;
        sector.parent = normalized.parent;
        bytes_copy(sector.name, normalized.name, sizeof(sector.name));
        sector.file_size = normalized.file_size;
        sector.data_lba = normalized.data_lba;
        sector.data_sectors = normalized.data_sectors;
        bytes_copy(sector.content, normalized.content, sizeof(sector.content));
        sector.data_checksum = normalized.data_checksum;
        sector.data_checksum_magic = normalized.data_checksum_magic;
        sector.checksum = checksum(&sector);
    }
    if (!blockdev_write(mounted_device, FS_NODE_LBA + node, 1, &sector))
        return 0;
    return blockdev_flush(mounted_device);
}

typedef struct {
    uint64_t start_lba;
    uint32_t sector_count;
} editekfs_extent_t;

/* Best-fit preserves the largest free runs for files that need them later. */
static int find_free_extent(uint32_t needed, uint64_t *start_lba) {
    if (!mounted_device || !needed || !start_lba) return 0;
    editekfs_extent_t extents[EDITEKFS_MAX_NODES];
    size_t extent_count=0;
    uint64_t data_start=mounted_super.data_start_lba;
    uint64_t data_end=data_start+mounted_super.data_sector_count;

    for(unsigned i=0;i<EDITEKFS_MAX_NODES;i++) {
        editekfs_node_t node;
        if(!editekfs_read_node(i,&node)) return 0;
        if(node.type!=2u || !node.data_sectors) continue;
        if(extent_count>=EDITEKFS_MAX_NODES) return 0;
        extents[extent_count].start_lba=node.data_lba;
        extents[extent_count].sector_count=node.data_sectors;
        ++extent_count;
    }

    /* Insertion sort is bounded by the fixed node-table size. */
    for(size_t i=1;i<extent_count;i++) {
        editekfs_extent_t current=extents[i];
        size_t j=i;
        while(j>0 && extents[j-1].start_lba>current.start_lba) {
            extents[j]=extents[j-1];
            --j;
        }
        extents[j]=current;
    }

    uint64_t cursor=data_start;
    uint64_t best_start=0;
    uint64_t best_gap=UINT64_MAX;
    for(size_t i=0;i<extent_count;i++) {
        uint64_t extent_start=extents[i].start_lba;
        uint64_t extent_count_sectors=extents[i].sector_count;
        if(extent_start<cursor || extent_start>data_end ||
           extent_count_sectors>data_end-extent_start) return 0;
        uint64_t gap=extent_start-cursor;
        if(gap>=needed && gap<best_gap) {
            best_start=cursor;
            best_gap=gap;
        }
        cursor=extent_start+extent_count_sectors;
    }

    uint64_t tail_gap=data_end-cursor;
    if(tail_gap>=needed && tail_gap<best_gap) {
        best_start=cursor;
        best_gap=tail_gap;
    }
    if(!best_start) return 0;
    *start_lba=best_start;
    return 1;
}

int editekfs_write_file(unsigned node, const void *data, size_t size) {
    if (!mounted_device || node >= EDITEKFS_MAX_NODES || (!data && size)) return 0;
    editekfs_node_t current;
    if (!editekfs_read_node(node, &current) || current.type != 2u) return 0;

    editekfs_node_t updated;
    bytes_copy(&updated, &current, sizeof(updated));
    bytes_zero(updated.content, sizeof(updated.content));
    updated.file_size = size;
    updated.data_checksum = file_data_checksum(data, size);
    updated.data_checksum_magic = EDITEKFS_DATA_CHECKSUM_MAGIC;
    updated.data_lba = 0;
    updated.data_sectors = 0;
    size_t preview = size < sizeof(updated.content) ? size : sizeof(updated.content);
    if (preview) bytes_copy(updated.content, data, preview);

    if (size <= EDITEKFS_CONTENT_MAX)
        return editekfs_write_node(node, &updated);

    if ((uint64_t)size > UINT64_MAX - (BLOCKDEV_SECTOR_SIZE - 1u)) return 0;
    uint64_t needed64 = ((uint64_t)size + BLOCKDEV_SECTOR_SIZE - 1u) /
                        BLOCKDEV_SECTOR_SIZE;
    if (!needed64 || needed64 > UINT32_MAX) return 0;
    uint32_t needed = (uint32_t)needed64;
    uint64_t start = 0;
    if (!find_free_extent(needed, &start)) return 0;

    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    const uint8_t *source = (const uint8_t *)data;
    size_t copied = 0;
    for (uint32_t i = 0; i < needed; ++i) {
        bytes_zero(sector, sizeof(sector));
        size_t remaining = size - copied;
        size_t amount = remaining < sizeof(sector) ? remaining : sizeof(sector);
        bytes_copy(sector, source + copied, amount);
        if (!blockdev_write(mounted_device, start + i, 1, sector)) return 0;
        copied += amount;
    }
    if (!blockdev_flush(mounted_device)) return 0;

    updated.data_lba = start;
    updated.data_sectors = needed;
    return editekfs_write_node(node, &updated);
}

int editekfs_copy_file(unsigned source_node, unsigned destination_node) {
    if (!mounted_device || source_node >= EDITEKFS_MAX_NODES ||
        destination_node >= EDITEKFS_MAX_NODES ||
        source_node == destination_node) return 0;
    editekfs_node_t source, destination, updated;
    if (!editekfs_read_node(source_node, &source) ||
        !editekfs_read_node(destination_node, &destination) ||
        source.type != 2u || destination.type != 2u ||
        destination.file_size || destination.data_sectors || destination.data_lba)
        return 0;

    /* Do not propagate corrupted payload bytes into a second file. */
    if (source.data_checksum_magic == EDITEKFS_DATA_CHECKSUM_MAGIC) {
        size_t verified_bytes = 0;
        if (!editekfs_read_file(source_node, 0, 0, 0, &verified_bytes))
            return 0;
    }

    bytes_copy(&updated, &destination, sizeof(updated));
    updated.file_size = source.file_size;
    updated.data_checksum = source.data_checksum;
    updated.data_checksum_magic = source.data_checksum_magic;
    updated.data_lba = 0;
    updated.data_sectors = 0;
    bytes_copy(updated.content, source.content, sizeof(updated.content));
    if (source.file_size <= EDITEKFS_CONTENT_MAX)
        return editekfs_write_node(destination_node, &updated);

    if (!source.data_sectors ||
        !extent_in_data_area(source.data_lba, source.data_sectors)) return 0;
    uint64_t new_start = 0;
    if (!find_free_extent(source.data_sectors, &new_start)) return 0;

    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    for (uint32_t i = 0; i < source.data_sectors; ++i) {
        if (!blockdev_read(mounted_device, source.data_lba + i, 1, sector) ||
            !blockdev_write(mounted_device, new_start + i, 1, sector))
            return 0;
    }
    if (!blockdev_flush(mounted_device)) return 0;
    updated.data_lba = new_start;
    updated.data_sectors = source.data_sectors;
    return editekfs_write_node(destination_node, &updated);
}

int editekfs_read_file(unsigned node, uint64_t offset, void *buffer,
                       size_t length, size_t *bytes_read) {
    if (bytes_read) *bytes_read = 0;
    if (!mounted_device || (!buffer && length) || !bytes_read) return 0;
    editekfs_node_t metadata;
    if (!editekfs_read_node(node, &metadata) || metadata.type != 2u ||
        offset > metadata.file_size) return 0;
    uint64_t remaining64 = metadata.file_size - offset;
    size_t amount = remaining64 < length ? (size_t)remaining64 : length;

    if (metadata.data_checksum_magic == EDITEKFS_DATA_CHECKSUM_MAGIC) {
        uint32_t hash = 2166136261u;
        if (!metadata.data_sectors) {
            if (metadata.file_size > sizeof(metadata.content)) return 0;
            hash = file_data_checksum(metadata.content,
                                      (size_t)metadata.file_size);
            if (hash != metadata.data_checksum) return 0;
            if (amount)
                bytes_copy(buffer, metadata.content + (size_t)offset, amount);
        } else {
            uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
            uint64_t position = 0;
            uint64_t request_end = offset + amount;
            size_t copied = 0;
            while (position < metadata.file_size) {
                uint64_t lba = metadata.data_lba +
                               position / BLOCKDEV_SECTOR_SIZE;
                if (!blockdev_read(mounted_device, lba, 1, sector)) return 0;
                size_t chunk = (size_t)(metadata.file_size - position);
                if (chunk > BLOCKDEV_SECTOR_SIZE)
                    chunk = BLOCKDEV_SECTOR_SIZE;
                hash = checksum_bytes(hash, sector, chunk);

                uint64_t chunk_end = position + chunk;
                uint64_t copy_start = offset > position ? offset : position;
                uint64_t copy_end = request_end < chunk_end
                    ? request_end : chunk_end;
                if (copy_start < copy_end) {
                    size_t source_offset = (size_t)(copy_start - position);
                    size_t destination_offset = copied;
                    size_t copy_length = (size_t)(copy_end - copy_start);
                    bytes_copy((uint8_t *)buffer + destination_offset,
                               sector + source_offset, copy_length);
                    copied += copy_length;
                }
                position = chunk_end;
            }
            if (hash != metadata.data_checksum || copied != amount) return 0;
        }
        *bytes_read = amount;
        return 1;
    }

    /* Legacy v2 files have no payload checksum; retain their range-read path. */
    if (!amount) return 1;
    if (!metadata.data_sectors) {
        if (offset + amount > sizeof(metadata.content)) return 0;
        bytes_copy(buffer, metadata.content + (size_t)offset, amount);
        *bytes_read = amount;
        return 1;
    }

    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t *destination = (uint8_t *)buffer;
    uint64_t position = offset;
    size_t copied = 0;
    while (copied < amount) {
        uint64_t lba = metadata.data_lba + position / BLOCKDEV_SECTOR_SIZE;
        size_t in_sector = (size_t)(position % BLOCKDEV_SECTOR_SIZE);
        if (!blockdev_read(mounted_device, lba, 1, sector)) return 0;
        size_t chunk = BLOCKDEV_SECTOR_SIZE - in_sector;
        if (chunk > amount - copied) chunk = amount - copied;
        bytes_copy(destination + copied, sector + in_sector, chunk);
        copied += chunk;
        position += chunk;
    }
    *bytes_read = copied;
    return 1;
}

int editekfs_mount(block_device_t *device) {
    mounted_device = 0;
    bytes_zero(&mounted_super, sizeof(mounted_super));
    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!device || device->sector_count < (uint64_t)FS_DATA_LBA + 1u ||
        !blockdev_read(device, FS_SUPER_LBA, 1, sector)) return 0;
    const fs_super_t *super = (const fs_super_t *)sector;
    if (!bytes_equal(super->magic, FS_SUPER_MAGIC, 8) ||
        super->version != EDITEKFS_VERSION ||
        super->node_count != EDITEKFS_MAX_NODES ||
        super->device_sectors > device->sector_count ||
        super->device_sectors < (uint64_t)FS_DATA_LBA + 1u ||
        super->data_start_lba != FS_DATA_LBA ||
        super->data_sector_count != super->device_sectors - super->data_start_lba)
        return 0;

    bytes_copy(&mounted_super, super, sizeof(mounted_super));
    mounted_device = device;
    for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i) {
        editekfs_node_t node;
        if (!editekfs_read_node(i, &node)) {
            mounted_device = 0;
            return 0;
        }
        if (node.type != 2u || !node.data_sectors) continue;
        for (unsigned j = 0; j < i; ++j) {
            editekfs_node_t other;
            if (!editekfs_read_node(j, &other)) {
                mounted_device = 0;
                return 0;
            }
            if (other.type == 2u && other.data_sectors &&
                extents_overlap(node.data_lba, node.data_sectors,
                                other.data_lba, other.data_sectors)) {
                mounted_device = 0;
                return 0;
            }
        }
    }
    if (!validate_node_tree()) {
        mounted_device = 0;
        return 0;
    }
    return 1;
}

int editekfs_is_v2(block_device_t *device) {
    fs_super_t super __attribute__((aligned(2)));
    if (!device || !device->read ||
        device->sector_count < (uint64_t)FS_DATA_LBA + 1u ||
        !blockdev_read(device, FS_SUPER_LBA, 1, &super))
        return 0;
    return bytes_equal(super.magic, FS_SUPER_MAGIC, sizeof(super.magic)) &&
           super.version == EDITEKFS_VERSION &&
           super.node_count == EDITEKFS_MAX_NODES &&
           super.device_sectors <= device->sector_count &&
           super.device_sectors >= (uint64_t)FS_DATA_LBA + 1u &&
           super.data_start_lba == FS_DATA_LBA &&
           super.data_sector_count ==
               super.device_sectors - super.data_start_lba;
}

int editekfs_is_v1(block_device_t *device) {
    static const uint8_t expected_magic[8] =
        {'E','D','I','T','E','K','F','S'};
    fs_v1_super_t super __attribute__((aligned(2)));
    if (!device || !device->read ||
        device->sector_count < (uint64_t)FS_NODE_LBA + EDITEKFS_MAX_NODES ||
        !blockdev_read(device, FS_SUPER_LBA, 1, &super))
        return 0;
    return bytes_equal(super.magic, expected_magic, sizeof(expected_magic)) &&
           super.version == 1u &&
           super.node_count == EDITEKFS_MAX_NODES &&
           super.device_sectors <= device->sector_count &&
           super.device_sectors >=
               (uint64_t)FS_NODE_LBA + EDITEKFS_MAX_NODES;
}


static uint32_t checksum_v1_node(const fs_v1_node_sector_t *node) {
    const uint8_t *bytes = (const uint8_t *)node;
    uint32_t hash = 2166136261u;
    return checksum_bytes(hash, bytes,
                          offsetof(fs_v1_node_sector_t, checksum));
}

static int v1_nodes_equal_name(const fs_v1_node_sector_t *a,
                               const fs_v1_node_sector_t *b) {
    size_t a_length = bounded_text_length(a->name, sizeof(a->name));
    size_t b_length = bounded_text_length(b->name, sizeof(b->name));
    return a_length == b_length &&
           bytes_equal(a->name, b->name, a_length);
}

static int same_block_device_name(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b && *a == *b) { ++a; ++b; }
    return *a == *b;
}

int editekfs_migrate_v1(block_device_t *source,
                        block_device_t *destination) {
    static const uint8_t expected_magic[8] = {'E','D','I','T','E','K','F','S'};
    fs_v1_super_t super __attribute__((aligned(2)));
    if (!source || !destination || source == destination ||
        (source->context == destination->context &&
         source->sector_count == destination->sector_count &&
         source->read == destination->read &&
         source->write == destination->write &&
         same_block_device_name(source->name, destination->name)) ||
        !source->read || !destination->read ||
        !destination->write || !destination->flush ||
        destination->sector_count < (uint64_t)FS_DATA_LBA + 1u ||
        source->sector_count < (uint64_t)FS_NODE_LBA + EDITEKFS_MAX_NODES ||
        !blockdev_read(source, FS_SUPER_LBA, 1, &super))
        return 0;

    if (!bytes_equal(super.magic, expected_magic, sizeof(expected_magic)) ||
        super.version != 1u || super.node_count != EDITEKFS_MAX_NODES ||
        super.device_sectors > source->sector_count ||
        super.device_sectors < (uint64_t)FS_NODE_LBA + EDITEKFS_MAX_NODES)
        return 0;

    for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i) {
        fs_v1_node_sector_t *node = &migration_nodes[i];
        if (!blockdev_read(source, FS_NODE_LBA + i, 1, node)) return 0;
        if (!node->magic) continue;
        if (node->magic != 0x45444E31u ||
            (node->type != 1u && node->type != 2u) ||
            node->parent < -1 ||
            node->parent >= (int16_t)EDITEKFS_MAX_NODES ||
            !node->name[0] || !valid_text(node->name, sizeof(node->name)) ||
            !valid_text(node->content, sizeof(node->content)) ||
            node->checksum != checksum_v1_node(node))
            return 0;
    }

    const fs_v1_node_sector_t *root = &migration_nodes[0];
    if (root->magic != 0x45444E31u || root->type != 1u ||
        root->parent != -1) return 0;

    for (unsigned i = 1; i < EDITEKFS_MAX_NODES; ++i) {
        const fs_v1_node_sector_t *node = &migration_nodes[i];
        if (!node->magic) continue;
        if (node->parent < 0 ||
            migration_nodes[(unsigned)node->parent].magic != 0x45444E31u ||
            migration_nodes[(unsigned)node->parent].type != 1u)
            return 0;
        for (unsigned j = 0; j < i; ++j) {
            const fs_v1_node_sector_t *other = &migration_nodes[j];
            if (other->magic && other->parent == node->parent &&
                v1_nodes_equal_name(node, other)) return 0;
        }
        int parent = node->parent;
        unsigned depth = 0;
        while (parent != 0 && depth++ < EDITEKFS_MAX_NODES) {
            if (parent < 0 || parent >= (int)EDITEKFS_MAX_NODES ||
                !migration_nodes[parent].magic ||
                migration_nodes[parent].type != 1u)
                return 0;
            parent = migration_nodes[parent].parent;
        }
        if (parent != 0) return 0;
    }

    /* Destination is separate: interruption cannot destroy the source volume. */
    if (!editekfs_format(destination)) return 0;
    for (unsigned i = 0; i < EDITEKFS_MAX_NODES; ++i) {
        const fs_v1_node_sector_t *old = &migration_nodes[i];
        if (!old->magic) continue;
        editekfs_node_t converted;
        bytes_zero(&converted, sizeof(converted));
        converted.type = old->type;
        converted.parent = old->parent;
        bytes_copy(converted.name, old->name, sizeof(converted.name));
        bytes_copy(converted.content, old->content, sizeof(converted.content));
        if (converted.type == 2u)
            converted.file_size = bounded_text_length(old->content,
                                                       sizeof(old->content));
        if (!editekfs_write_node(i, &converted)) {
            mounted_device = 0;
            return 0;
        }
    }
    return editekfs_mount(destination);
}

int editekfs_is_mounted(void) { return mounted_device != 0; }
