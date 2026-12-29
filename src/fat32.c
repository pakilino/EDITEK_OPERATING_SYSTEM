#include "fat32.h"
#include <stddef.h>
#include <stdint.h>

#define FAT32_SECTOR_SIZE 512u
#define FAT32_EOC_MIN 0x0FFFFFF8u
#define FAT32_BAD_CLUSTER 0x0FFFFFF7u
#define FAT32_RESERVED_MIN 0x0FFFFFF0u

static uint16_t read_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void copy_bytes(void *destination, const void *source, size_t count) {
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    for (size_t i = 0; i < count; ++i) out[i] = in[i];
}
static int power_of_two(uint32_t value) {
    return value && !(value & (value - 1u));
}
static uint32_t fat32_next_cluster(fat32_fs_t *fs, uint32_t cluster) {
    if (!fs || !fs->mounted || cluster < 2u || cluster > fs->max_cluster)
        return 0;
    uint64_t byte_offset = (uint64_t)cluster * 4u;
    uint64_t fat_sector = (uint64_t)fs->reserved_sectors +
                          (uint64_t)fs->active_fat * fs->sectors_per_fat +
                          byte_offset / FAT32_SECTOR_SIZE;
    uint64_t fat_bytes = (uint64_t)fs->sectors_per_fat * FAT32_SECTOR_SIZE;
    if (byte_offset + 4u > fat_bytes) return 0;

    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, fat_sector, 1, sector)) return 0;
    uint32_t next = read_le32(sector + (byte_offset % FAT32_SECTOR_SIZE)) &
                    0x0FFFFFFFu;
    if (next >= FAT32_EOC_MIN) return 0xFFFFFFFFu;
    if (next == 0u || next == 1u || next == FAT32_BAD_CLUSTER ||
        next >= FAT32_RESERVED_MIN || next > fs->max_cluster)
        return 0;
    return next;
}

/* Returns 1 for a next cluster, 0 for EOC, and -1 for corruption/cycles. */
static int advance_chain(fat32_fs_t *fs, uint32_t *current,
                         uint32_t *slow, uint32_t *fast) {
    uint32_t next = fat32_next_cluster(fs, *current);
    if (next == 0xFFFFFFFFu) return 0;
    if (!next) return -1;
    *current = next;

    if (*slow != 0xFFFFFFFFu) {
        uint32_t value = fat32_next_cluster(fs, *slow);
        if (!value) return -1;
        *slow = value;
    }
    if (*fast != 0xFFFFFFFFu) {
        uint32_t first = fat32_next_cluster(fs, *fast);
        if (!first) return -1;
        if (first == 0xFFFFFFFFu) {
            *fast = first;
        } else {
            uint32_t second = fat32_next_cluster(fs, first);
            if (!second) return -1;
            *fast = second;
        }
    }
    if (*slow != 0xFFFFFFFFu && *fast != 0xFFFFFFFFu &&
        *slow == *fast)
        return -1;
    return 1;
}

static int cluster_lba(fat32_fs_t *fs, uint32_t cluster, uint64_t *lba) {
    if (!fs || !fs->mounted || !lba || cluster < 2u ||
        cluster > fs->max_cluster)
        return 0;
    uint64_t sector = (uint64_t)fs->first_data_sector +
        (uint64_t)(cluster - 2u) * fs->sectors_per_cluster;
    if (sector > fs->total_sectors ||
        fs->sectors_per_cluster > fs->total_sectors - sector)
        return 0;
    *lba = sector;
    return 1;
}

int fat32_mount(fat32_fs_t *fs, block_device_t *device) {
    if (!fs) return 0;
    fs->mounted = 0;
    if (!device || !device->read ||
        device->sector_count < 1u) return 0;

    uint8_t boot[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!blockdev_read(device, 0, 1, boot) ||
        boot[510] != 0x55u || boot[511] != 0xAAu)
        return 0;

    uint32_t bytes_per_sector = read_le16(boot + 11);
    uint32_t sectors_per_cluster = boot[13];
    uint32_t reserved = read_le16(boot + 14);
    uint32_t fats = boot[16];
    uint32_t root_entries = read_le16(boot + 17);
    uint32_t total16 = read_le16(boot + 19);
    uint32_t fat_size16 = read_le16(boot + 22);
    uint32_t total32 = read_le32(boot + 32);
    uint32_t fat_size32 = read_le32(boot + 36);
    uint32_t root_cluster = read_le32(boot + 44) & 0x0FFFFFFFu;
    uint32_t ext_flags = read_le16(boot + 40);
    uint32_t active_fat = (ext_flags & 0x0080u)
        ? (ext_flags & 0x000Fu) : 0u;
    uint32_t total = total32 ? total32 : total16;

    if (bytes_per_sector != FAT32_SECTOR_SIZE ||
        !power_of_two(sectors_per_cluster) || sectors_per_cluster > 128u ||
        !reserved || (fats != 1u && fats != 2u) ||
        root_entries != 0u || fat_size16 != 0u || !fat_size32 ||
        ((ext_flags & 0x0080u) && active_fat >= fats) ||
        !total || total > device->sector_count || root_cluster < 2u)
        return 0;

    uint64_t first_data = (uint64_t)reserved +
                          (uint64_t)fats * fat_size32;
    if (first_data >= total) return 0;
    uint32_t cluster_count =
        (uint32_t)((total - first_data) / sectors_per_cluster);
    if (!cluster_count || cluster_count > 0x0FFFFFEEu) return 0;
    uint32_t max_cluster = cluster_count + 1u;
    uint64_t fat_capacity = (uint64_t)fat_size32 *
                            FAT32_SECTOR_SIZE / 4u;
    if (fat_capacity < (uint64_t)max_cluster + 1u ||
        root_cluster > max_cluster)
        return 0;

    fs->device = device;
    fs->sectors_per_cluster = sectors_per_cluster;
    fs->reserved_sectors = reserved;
    fs->fat_count = fats;
    fs->active_fat = active_fat;
    fs->sectors_per_fat = fat_size32;
    fs->root_cluster = root_cluster;
    fs->total_sectors = total;
    fs->first_data_sector = (uint32_t)first_data;
    fs->cluster_count = cluster_count;
    fs->max_cluster = max_cluster;
    fs->mounted = 1;
    return 1;
}

static int decode_short_name(const uint8_t *raw, char *out, size_t capacity) {
    if (!raw || !out || capacity < FAT32_NAME_MAX + 1u) return 0;
    size_t position = 0;
    for (size_t i = 0; i < 8u && raw[i] != ' '; ++i) {
        if (position + 1u >= capacity) return 0;
        out[position++] = (char)raw[i];
    }
    size_t extension_length = 0;
    for (size_t i = 8u; i < 11u; ++i)
        if (raw[i] != ' ') ++extension_length;
    if (extension_length) {
        if (position + 1u >= capacity) return 0;
        out[position++] = '.';
        for (size_t i = 8u; i < 11u && raw[i] != ' '; ++i) {
            if (position + 1u >= capacity) return 0;
            out[position++] = (char)raw[i];
        }
    }
    out[position] = 0;
    return position != 0;
}

int fat32_list_root(fat32_fs_t *fs, fat32_dirent_t *entries,
                    size_t capacity, size_t *count) {
    if (!fs || !fs->mounted || !count || (capacity && !entries)) return 0;
    *count = 0;
    uint32_t cluster = fs->root_cluster;
    uint32_t slow = cluster, fast = cluster;
    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));

    for (uint32_t hops = 0; hops < fs->cluster_count; ++hops) {
        uint64_t first_lba = 0;
        if (!cluster_lba(fs, cluster, &first_lba)) return 0;
        for (uint32_t s = 0; s < fs->sectors_per_cluster; ++s) {
            if (!blockdev_read(fs->device, first_lba + s, 1, sector))
                return 0;
            for (size_t offset = 0; offset < FAT32_SECTOR_SIZE;
                 offset += 32u) {
                const uint8_t *raw = sector + offset;
                if (raw[0] == 0u) return 1;
                if (raw[0] == 0xE5u || raw[11] == 0x0Fu ||
                    (raw[11] & 0x08u))
                    continue;
                if (raw[0] == '.' || !capacity || *count >= capacity)
                    continue;
                fat32_dirent_t entry = {0};
                if (!decode_short_name(raw, entry.name, sizeof(entry.name)))
                    continue;
                entry.attributes = raw[11];
                entry.first_cluster =
                    ((uint32_t)read_le16(raw + 20) << 16) |
                    read_le16(raw + 26);
                entry.size = read_le32(raw + 28);
                if (entry.size && (entry.first_cluster < 2u ||
                                   entry.first_cluster > fs->max_cluster))
                    return 0;
                entries[*count] = entry;
                ++*count;
            }
        }
        int chain_status = advance_chain(fs, &cluster, &slow, &fast);
        if (chain_status == 0) return 1;
        if (chain_status < 0) return 0;
    }
    return 0;
}

int fat32_read_file(fat32_fs_t *fs, const fat32_dirent_t *file,
                    uint64_t offset, void *buffer, size_t length) {
    if (!fs || !fs->mounted || !file || (length && !buffer) ||
        offset > file->size || (uint64_t)length > file->size - offset)
        return 0;
    if (!length) return 1;
    if ((file->attributes & 0x10u) || file->first_cluster < 2u ||
        file->first_cluster > fs->max_cluster)
        return 0;

    uint64_t cluster_bytes =
        (uint64_t)fs->sectors_per_cluster * FAT32_SECTOR_SIZE;
    uint64_t clusters_to_skip = offset / cluster_bytes;
    size_t offset_in_cluster = (size_t)(offset % cluster_bytes);
    uint32_t cluster = file->first_cluster;

    if (clusters_to_skip >= fs->cluster_count) return 0;
    uint32_t slow = cluster, fast = cluster;
    for (uint64_t i = 0; i < clusters_to_skip; ++i) {
        int chain_status = advance_chain(fs, &cluster, &slow, &fast);
        if (chain_status != 1) return 0;
    }

    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t *output = (uint8_t *)buffer;
    size_t copied = 0;
    for (uint32_t hops = 0; hops < fs->cluster_count && copied < length;
         ++hops) {
        uint64_t first_lba = 0;
        if (!cluster_lba(fs, cluster, &first_lba)) return 0;
        for (uint32_t s = 0; s < fs->sectors_per_cluster &&
             copied < length; ++s) {
            uint64_t sector_start = (uint64_t)s * FAT32_SECTOR_SIZE;
            if (offset_in_cluster >= sector_start + FAT32_SECTOR_SIZE)
                continue;
            if (!blockdev_read(fs->device, first_lba + s, 1, sector))
                return 0;
            size_t in_sector = offset_in_cluster > sector_start
                ? (size_t)(offset_in_cluster - sector_start) : 0u;
            size_t chunk = FAT32_SECTOR_SIZE - in_sector;
            if (chunk > length - copied) chunk = length - copied;
            copy_bytes(output + copied, sector + in_sector, chunk);
            copied += chunk;
        }
        offset_in_cluster = 0;
        if (copied == length) return 1;
        int chain_status = advance_chain(fs, &cluster, &slow, &fast);
        if (chain_status != 1) return 0;
    }
    return 0;
}
