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

static int cluster_lba(fat32_fs_t *fs, uint32_t cluster, uint64_t *lba);

static void write_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static int fat32_read_fat_entry(fat32_fs_t *fs, uint32_t cluster,
                                uint32_t *value) {
    if (!fs || !fs->mounted || !value || cluster < 2u ||
        cluster > fs->max_cluster) return 0;
    uint64_t byte_offset = (uint64_t)cluster * 4u;
    if (byte_offset + 4u > (uint64_t)fs->sectors_per_fat *
                              FAT32_SECTOR_SIZE) return 0;
    uint64_t lba = (uint64_t)fs->reserved_sectors +
        (uint64_t)fs->active_fat * fs->sectors_per_fat +
        byte_offset / FAT32_SECTOR_SIZE;
    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, lba, 1, sector)) return 0;
    *value = read_le32(sector + (byte_offset % FAT32_SECTOR_SIZE)) &
             0x0FFFFFFFu;
    return 1;
}

static int fat32_write_fat_entry(fat32_fs_t *fs, uint32_t cluster,
                                 uint32_t value) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        cluster < 2u || cluster > fs->max_cluster ||
        value > 0x0FFFFFFFu) return 0;
    uint64_t byte_offset = (uint64_t)cluster * 4u;
    if (byte_offset + 4u > (uint64_t)fs->sectors_per_fat *
                              FAT32_SECTOR_SIZE) return 0;
    uint32_t first_fat = fs->fat_mirroring_enabled ? 0u : fs->active_fat;
    uint32_t fat_limit = fs->fat_mirroring_enabled ? fs->fat_count
                                                   : fs->active_fat + 1u;
    uint32_t copy_count = fat_limit - first_fat;
    if (!copy_count || copy_count > 2u) return 0;

    uint8_t original[2][FAT32_SECTOR_SIZE]
        __attribute__((aligned(2)));
    uint8_t updated[2][FAT32_SECTOR_SIZE]
        __attribute__((aligned(2)));
    uint64_t lbas[2];
    size_t offset = (size_t)(byte_offset % FAT32_SECTOR_SIZE);

    for (uint32_t i = 0; i < copy_count; ++i) {
        uint32_t fat = first_fat + i;
        lbas[i] = (uint64_t)fs->reserved_sectors +
            (uint64_t)fat * fs->sectors_per_fat +
            byte_offset / FAT32_SECTOR_SIZE;
        if (!blockdev_read(fs->device, lbas[i], 1, original[i])) return 0;
        copy_bytes(updated[i], original[i], FAT32_SECTOR_SIZE);
        uint32_t old_value = read_le32(updated[i] + offset);
        write_le32(updated[i] + offset,
                   (old_value & 0xF0000000u) | value);
    }

    uint32_t written = 0u;
    for (; written < copy_count; ++written) {
        if (!blockdev_write(fs->device, lbas[written], 1,
                            updated[written])) {
            /* A failed sector write may have partially reached the device. */
            for (uint32_t rollback = 0; rollback <= written; ++rollback)
                (void)blockdev_write(fs->device, lbas[rollback],
                                     1, original[rollback]);
            (void)blockdev_flush(fs->device);
            return 0;
        }
    }
    if (blockdev_flush(fs->device)) return 1;

    /* Best-effort rollback keeps mirrored FAT copies consistent on errors. */
    for (uint32_t rollback = 0; rollback < copy_count; ++rollback)
        (void)blockdev_write(fs->device, lbas[rollback], 1,
                             original[rollback]);
    (void)blockdev_flush(fs->device);
    return 0;
}

int fat32_allocate_cluster(fat32_fs_t *fs, uint32_t *cluster_out) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !cluster_out) return 0;
    uint32_t candidate = fs->next_free_hint;
    if (candidate < 2u || candidate > fs->max_cluster) candidate = 2u;
    uint32_t free_cluster = 0u;
    for (uint32_t scanned = 0; scanned < fs->cluster_count; ++scanned) {
        uint32_t entry = 0u;
        if (!fat32_read_fat_entry(fs, candidate, &entry)) return 0;
        if (entry == 0u) {
            free_cluster = candidate;
            break;
        }
        candidate = candidate == fs->max_cluster ? 2u : candidate + 1u;
    }
    if (!free_cluster) return 0;

    /* Zero all data sectors before marking this cluster allocated. */
    uint64_t first_lba = 0u;
    if (!cluster_lba(fs, free_cluster, &first_lba)) return 0;
    uint8_t zero_sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2))) = {0};
    for (uint32_t i = 0; i < fs->sectors_per_cluster; ++i)
        if (!blockdev_write(fs->device, first_lba + i, 1, zero_sector))
            return 0;
    if (!blockdev_flush(fs->device)) return 0;
    if (!fat32_write_fat_entry(fs, free_cluster, 0x0FFFFFFFu)) return 0;

    fs->next_free_hint = free_cluster == fs->max_cluster
        ? 2u : free_cluster + 1u;
    *cluster_out = free_cluster;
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

int fat32_count_free_clusters(fat32_fs_t *fs, uint32_t *free_count) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->read ||
        !free_count || !fs->sectors_per_fat || !fs->sectors_per_cluster ||
        fs->max_cluster < 2u)
        return 0;
    uint32_t fat_index = fs->fat_mirroring_enabled ? 0u : fs->active_fat;
    if (fat_index >= fs->fat_count) return 0;
    uint64_t fat_start = (uint64_t)fs->reserved_sectors +
                         (uint64_t)fat_index * fs->sectors_per_fat;
    if (fat_start + fs->sectors_per_fat > fs->total_sectors) return 0;

    uint32_t available = 0u;
    uint8_t sector[512] __attribute__((aligned(2)));
    for (uint32_t sector_index = 0; sector_index < fs->sectors_per_fat;
         ++sector_index) {
        if (!blockdev_read(fs->device, fat_start + sector_index, 1u, sector))
            return 0;
        uint64_t first_entry = (uint64_t)sector_index * 128u;
        for (uint32_t entry_index = 0; entry_index < 128u; ++entry_index) {
            uint64_t cluster = first_entry + entry_index;
            if (cluster < 2u || cluster > fs->max_cluster) continue;
            uint32_t value = (uint32_t)sector[entry_index * 4u] |
                ((uint32_t)sector[entry_index * 4u + 1u] << 8) |
                ((uint32_t)sector[entry_index * 4u + 2u] << 16) |
                ((uint32_t)sector[entry_index * 4u + 3u] << 24);
            if ((value & 0x0FFFFFFFu) == 0u) ++available;
        }
    }
    *free_count = available;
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
    uint32_t fs_version = read_le16(boot + 42);
    uint32_t ext_flags = read_le16(boot + 40);
    uint32_t active_fat = (ext_flags & 0x0080u)
        ? (ext_flags & 0x000Fu) : 0u;
    uint32_t total = total32;

    if (bytes_per_sector != FAT32_SECTOR_SIZE ||
        !power_of_two(sectors_per_cluster) || sectors_per_cluster > 128u ||
        !reserved || (fats != 1u && fats != 2u) ||
        root_entries != 0u || total16 != 0u || fat_size16 != 0u ||
        !fat_size32 ||
        fs_version != 0u ||
        ((ext_flags & 0x0080u) && active_fat >= fats) ||
        (ext_flags & 0xFF70u) != 0u ||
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
    fs->fat_mirroring_enabled = (ext_flags & 0x0080u) == 0u;
    fs->next_free_hint = 2u;
    fs->sectors_per_fat = fat_size32;
    fs->root_cluster = root_cluster;
    fs->total_sectors = total;
    fs->first_data_sector = (uint32_t)first_data;
    fs->cluster_count = cluster_count;
    fs->max_cluster = max_cluster;
    fs->mounted = 1;
    /* The root directory must already own an allocated cluster. */
    if (!fat32_next_cluster(fs, root_cluster)) {
        fs->mounted = 0;
        return 0;
    }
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


static uint8_t short_name_checksum(const uint8_t *name) {
    uint8_t checksum = 0;
    for (size_t i = 0; i < 11u; ++i)
        checksum = (uint8_t)(((checksum & 1u) ? 0x80u : 0u) +
                             (checksum >> 1) + name[i]);
    return checksum;
}

static uint16_t lfn_character(const uint8_t *entry, size_t index) {
    static const uint8_t offsets[13] = {
        1u, 3u, 5u, 7u, 9u, 14u, 16u,
        18u, 20u, 22u, 24u, 28u, 30u
    };
    return read_le16(entry + offsets[index]);
}

static void reset_lfn(char *name, uint8_t *expected,
                      uint8_t *checksum, int *valid) {
    for (size_t i = 0; i <= FAT32_NAME_MAX; ++i) name[i] = 0;
    *expected = 0;
    *checksum = 0;
    *valid = 0;
}

int fat32_list_directory_page(fat32_fs_t *fs, uint32_t directory_cluster,
                              size_t start_index, fat32_dirent_t *entries,
                              size_t capacity, size_t *count, int *has_more) {
    if (!count) return 0;
    *count = 0;
    if (has_more) *has_more = 0;
    if (!fs || !fs->mounted || (capacity && !entries) ||
        directory_cluster < 2u || directory_cluster > fs->max_cluster)
        return 0;
    uint32_t cluster = directory_cluster;
    uint32_t slow = cluster, fast = cluster;
    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    char long_name[FAT32_NAME_MAX + 1u];
    uint8_t lfn_expected = 0, lfn_checksum = 0;
    int lfn_valid = 0;
    size_t logical_index = 0;
    reset_lfn(long_name, &lfn_expected, &lfn_checksum, &lfn_valid);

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
                if (raw[0] == 0xE5u) {
                    reset_lfn(long_name, &lfn_expected, &lfn_checksum,
                              &lfn_valid);
                    continue;
                }
                if (raw[11] == 0x0Fu) {
                    uint8_t sequence = raw[0] & 0x1Fu;
                    if (raw[0] & 0x40u) {
                        reset_lfn(long_name, &lfn_expected, &lfn_checksum,
                                  &lfn_valid);
                        if (!sequence || sequence > 20u) continue;
                        lfn_expected = sequence;
                        lfn_checksum = raw[13];
                        lfn_valid = 1;
                    }
                    if (!lfn_valid || !sequence ||
                        sequence != lfn_expected ||
                        (raw[0] & 0xA0u) || raw[12] != 0u ||
                        read_le16(raw + 26) != 0u ||
                        raw[13] != lfn_checksum) {
                        reset_lfn(long_name, &lfn_expected, &lfn_checksum,
                                  &lfn_valid);
                        continue;
                    }
                    size_t base = (size_t)(sequence - 1u) * 13u;
                    for (size_t i = 0; i < 13u; ++i) {
                        size_t position = base + i;
                        uint16_t character = lfn_character(raw, i);
                        if (character == 0xFFFFu || character == 0u) {
                            if (position <= FAT32_NAME_MAX)
                                long_name[position] = 0;
                            continue;
                        }
                        if (position >= FAT32_NAME_MAX ||
                            character < 0x20u || character > 0x7Eu) {
                            lfn_valid = 0;
                            continue;
                        }
                        long_name[position] = (char)character;
                    }
                    --lfn_expected;
                    continue;
                }
                if (raw[11] & 0x08u) {
                    reset_lfn(long_name, &lfn_expected, &lfn_checksum,
                              &lfn_valid);
                    continue;
                }
                if (raw[0] == '.') {
                    reset_lfn(long_name, &lfn_expected, &lfn_checksum,
                              &lfn_valid);
                    continue;
                }

                fat32_dirent_t entry = {0};
                int use_long_name = lfn_valid && lfn_expected == 0u &&
                    lfn_checksum == short_name_checksum(raw);
                size_t name_length = 0;
                if (use_long_name) {
                    while (name_length < FAT32_NAME_MAX &&
                           long_name[name_length])
                        ++name_length;
                    if (!name_length) use_long_name = 0;
                }
                if (use_long_name) {
                    copy_bytes(entry.name, long_name, name_length);
                    entry.name[name_length] = 0;
                } else if (!decode_short_name(raw, entry.name,
                                              sizeof(entry.name))) {
                    reset_lfn(long_name, &lfn_expected, &lfn_checksum,
                              &lfn_valid);
                    continue;
                }
                entry.attributes = raw[11];
                entry.first_cluster =
                    ((uint32_t)read_le16(raw + 20) << 16) |
                    read_le16(raw + 26);
                entry.size = read_le32(raw + 28);
                if ((entry.first_cluster != 0u &&
                     (entry.first_cluster < 2u ||
                      entry.first_cluster > fs->max_cluster)) ||
                    ((entry.attributes & 0x10u) &&
                     entry.first_cluster == 0u) ||
                    (entry.size && entry.first_cluster == 0u))
                    return 0;
                if (logical_index++ < start_index) {
                    reset_lfn(long_name, &lfn_expected, &lfn_checksum,
                              &lfn_valid);
                    continue;
                }
                if (*count >= capacity) {
                    if (has_more) *has_more = 1;
                    return 1;
                }
                fat32_dirent_t *destination = &entries[*count];
                for (size_t character = 0;
                     character <= FAT32_NAME_MAX; ++character)
                    destination->name[character] = entry.name[character];
                destination->attributes = entry.attributes;
                destination->first_cluster = entry.first_cluster;
                destination->size = entry.size;
                destination->directory_sector = first_lba + s;
                destination->directory_offset = (uint16_t)offset;
                destination->parent_cluster = directory_cluster;
                ++*count;
                reset_lfn(long_name, &lfn_expected, &lfn_checksum,
                          &lfn_valid);
            }
        }
        int chain_status = advance_chain(fs, &cluster, &slow, &fast);
        if (chain_status == 0) return 1;
        if (chain_status < 0) return 0;
    }
    return 0;
}

int fat32_list_directory(fat32_fs_t *fs, uint32_t directory_cluster,
                         fat32_dirent_t *entries, size_t capacity,
                         size_t *count) {
    return fat32_list_directory_page(fs, directory_cluster, 0u, entries,
                                     capacity, count, NULL);
}

int fat32_list_root(fat32_fs_t *fs, fat32_dirent_t *entries,
                    size_t capacity, size_t *count) {
    if (!count) return 0;
    *count = 0;
    if (!fs || !fs->mounted) return 0;
    return fat32_list_directory(fs, fs->root_cluster, entries, capacity,
                                count);
}

static int fat32_directory_entry_matches(const uint8_t *sector,
                                           const fat32_dirent_t *file);

static int fat32_write_directory_slot(fat32_fs_t *fs, uint64_t lba,
                                       uint16_t offset,
                                       const uint8_t entry[32]);

static int fat32_mark_entry_deleted(fat32_fs_t *fs,
                                    const fat32_dirent_t *entry) {
    if (!fs || !entry) return 0;
    uint8_t target_sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t original_target[FAT32_SECTOR_SIZE]
        __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, entry->directory_sector, 1u,
                       target_sector) ||
        !fat32_directory_entry_matches(target_sector, entry))
        return 0;
    copy_bytes(original_target, target_sector, sizeof(original_target));

    uint64_t lfn_lba[20] = {0u};
    uint16_t lfn_offset[20] = {0u};
    uint8_t lfn_raw[20][32] = {{0u}};
    size_t lfn_count = 0u;
    if (entry->parent_cluster >= 2u &&
        entry->parent_cluster <= fs->max_cluster) {
        uint32_t cluster = entry->parent_cluster;
        uint32_t slow = cluster, fast = cluster;
        uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
        uint64_t pending_lba[20] = {0u};
        uint16_t pending_offset[20] = {0u};
        uint8_t pending_raw[20][32] = {{0u}};
        size_t pending_count = 0u;
        int target_found = 0;

        for (uint32_t hops = 0u; hops < fs->cluster_count; ++hops) {
            uint64_t first_lba = 0u;
            if (!cluster_lba(fs, cluster, &first_lba)) return 0;
            for (uint32_t si = 0u; si < fs->sectors_per_cluster; ++si) {
                if (!blockdev_read(fs->device, first_lba + si, 1u, sector))
                    return 0;
                for (size_t offset = 0u; offset < FAT32_SECTOR_SIZE;
                     offset += 32u) {
                    const uint8_t *raw = sector + offset;
                    if (raw[0] == 0u) goto delete_scan_complete;
                    if (raw[0] == 0xE5u) {
                        pending_count = 0u;
                        continue;
                    }
                    if (raw[11] == 0x0Fu) {
                        if (pending_count < 20u) {
                            pending_lba[pending_count] = first_lba + si;
                            pending_offset[pending_count] = (uint16_t)offset;
                            copy_bytes(pending_raw[pending_count], raw, 32u);
                            ++pending_count;
                        } else {
                            pending_count = 0u;
                        }
                        continue;
                    }
                    if (raw[11] & 0x08u) {
                        pending_count = 0u;
                        continue;
                    }
                    if (first_lba + si == entry->directory_sector &&
                        offset == entry->directory_offset) {
                        target_found = 1;
                        uint8_t checksum = short_name_checksum(raw);
                        int valid = pending_count > 0u && pending_count <= 20u;
                        for (size_t i = 0u; valid && i < pending_count; ++i) {
                            uint8_t sequence = (uint8_t)(pending_count - i);
                            uint8_t expected = (uint8_t)(
                                sequence | (i == 0u ? 0x40u : 0u));
                            const uint8_t *lfn = pending_raw[i];
                            if (lfn[0] != expected || lfn[11] != 0x0Fu ||
                                lfn[12] != 0u || lfn[13] != checksum ||
                                read_le16(lfn + 26u) != 0u)
                                valid = 0;
                        }
                        if (valid) {
                            lfn_count = pending_count;
                            for (size_t i = 0u; i < lfn_count; ++i) {
                                lfn_lba[i] = pending_lba[i];
                                lfn_offset[i] = pending_offset[i];
                                copy_bytes(lfn_raw[i], pending_raw[i], 32u);
                            }
                        }
                        goto delete_scan_complete;
                    }
                    pending_count = 0u;
                }
            }
            {
                int status = advance_chain(fs, &cluster, &slow, &fast);
                if (status == 0) break;
                if (status < 0) return 0;
            }
        }
delete_scan_complete:
        if (!target_found) return 0;
    }

    target_sector[entry->directory_offset] = 0xE5u;
    if (!blockdev_write(fs->device, entry->directory_sector, 1u,
                        target_sector) ||
        !blockdev_flush(fs->device)) {
        (void)blockdev_write(fs->device, entry->directory_sector, 1u,
                             original_target);
        (void)blockdev_flush(fs->device);
        return 0;
    }

    for (size_t i = 0u; i < lfn_count; ++i) {
        uint8_t deleted[32];
        copy_bytes(deleted, lfn_raw[i], sizeof(deleted));
        deleted[0] = 0xE5u;
        if (!fat32_write_directory_slot(fs, lfn_lba[i], lfn_offset[i],
                                        deleted)) {
            (void)blockdev_write(fs->device, entry->directory_sector, 1u,
                                 original_target);
            (void)blockdev_flush(fs->device);
            for (size_t j = 0u; j < i; ++j)
                (void)fat32_write_directory_slot(fs, lfn_lba[j],
                    lfn_offset[j], lfn_raw[j]);
            return 0;
        }
    }
    return 1;
}

static void fat32_set_entry_cluster(uint8_t *entry, uint32_t cluster) {
    entry[20] = (uint8_t)(cluster >> 16);
    entry[21] = (uint8_t)(cluster >> 24);
    entry[26] = (uint8_t)cluster;
    entry[27] = (uint8_t)(cluster >> 8);
}

int fat32_create_directory(fat32_fs_t *fs,
                           const fat32_dirent_t *parent,
                           const char *name, fat32_dirent_t *created) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !created)
        return 0;
    uint32_t parent_cluster = parent ? parent->first_cluster : fs->root_cluster;
    fat32_dirent_t temporary;
    if (!fat32_create_file(fs, parent, name, &temporary) &&
        !fat32_create_file_lfn13(fs, parent, name, &temporary))
        return 0;

    uint32_t directory_cluster = 0u;
    if (!fat32_allocate_cluster(fs, &directory_cluster)) {
        (void)fat32_mark_entry_deleted(fs, &temporary);
        return 0;
    }
    uint64_t directory_lba = 0u;
    uint8_t directory_sector[FAT32_SECTOR_SIZE]
        __attribute__((aligned(2))) = {0};
    if (!cluster_lba(fs, directory_cluster, &directory_lba)) {
        (void)fat32_write_fat_entry(fs, directory_cluster, 0u);
        (void)fat32_mark_entry_deleted(fs, &temporary);
        return 0;
    }
    uint8_t *dot = directory_sector;
    dot[0] = '.';
    for (size_t i = 1u; i < 11u; ++i) dot[i] = ' ';
    dot[11] = 0x10u;
    fat32_set_entry_cluster(dot, directory_cluster);
    uint8_t *dotdot = directory_sector + 32u;
    dotdot[0] = '.';
    dotdot[1] = '.';
    for (size_t i = 2u; i < 11u; ++i) dotdot[i] = ' ';
    dotdot[11] = 0x10u;
    fat32_set_entry_cluster(dotdot, parent_cluster);
    if (!blockdev_write(fs->device, directory_lba, 1u, directory_sector) ||
        !blockdev_flush(fs->device)) {
        (void)fat32_write_fat_entry(fs, directory_cluster, 0u);
        (void)fat32_mark_entry_deleted(fs, &temporary);
        return 0;
    }

    uint8_t parent_sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t original_parent_sector[FAT32_SECTOR_SIZE]
        __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, temporary.directory_sector, 1u,
                       parent_sector) ||
        !fat32_directory_entry_matches(parent_sector, &temporary)) {
        (void)fat32_write_fat_entry(fs, directory_cluster, 0u);
        (void)fat32_mark_entry_deleted(fs, &temporary);
        return 0;
    }
    copy_bytes(original_parent_sector, parent_sector,
               sizeof(original_parent_sector));
    uint8_t *entry = parent_sector + temporary.directory_offset;
    entry[11] = 0x10u;
    fat32_set_entry_cluster(entry, directory_cluster);
    if (!blockdev_write(fs->device, temporary.directory_sector, 1u,
                        parent_sector) ||
        !blockdev_flush(fs->device)) {
        if (blockdev_write(fs->device, temporary.directory_sector, 1u,
                           original_parent_sector) &&
            blockdev_flush(fs->device)) {
            (void)fat32_write_fat_entry(fs, directory_cluster, 0u);
            (void)fat32_mark_entry_deleted(fs, &temporary);
        }
        return 0;
    }
    copy_bytes(created, &temporary, sizeof(*created));
    created->attributes = 0x10u;
    created->first_cluster = directory_cluster;
    return 1;
}

static int fat32_encode_short_name(const char *name, uint8_t output[11]);

static int fat32_write_directory_slot(fat32_fs_t *fs, uint64_t lba,
                                       uint16_t offset,
                                       const uint8_t entry[32]) {
    if (offset > FAT32_SECTOR_SIZE - 32u || (offset % 32u) != 0u)
        return 0;
    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    uint8_t original[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, lba, 1u, sector)) return 0;
    copy_bytes(original, sector, sizeof(original));
    copy_bytes(sector + offset, entry, 32u);
    if (!blockdev_write(fs->device, lba, 1u, sector) ||
        !blockdev_flush(fs->device)) {
        (void)blockdev_write(fs->device, lba, 1u, original);
        (void)blockdev_flush(fs->device);
        return 0;
    }
    return 1;
}

static void fat32_delete_directory_slot(fat32_fs_t *fs, uint64_t lba,
                                         uint16_t offset) {
    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, lba, 1u, sector)) return;
    sector[offset] = 0xE5u;
    (void)blockdev_write(fs->device, lba, 1u, sector);
    (void)blockdev_flush(fs->device);
}

static int fat32_encode_lfn_alias(const char *name, size_t length,
                                  uint8_t alias[11]) {
    size_t extension_start = length;
    for (size_t i = 0u; i < length; ++i) {
        if (name[i] == '.') extension_start = i;
    }
    if (!extension_start) return 0;
    for (size_t i = 0u; i < 11u; ++i) alias[i] = ' ';

    size_t base_length = extension_start;
    size_t copied = base_length < 5u ? base_length : 5u;
    for (size_t i = 0u; i < copied; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
        alias[i] = ((ch >= 'A' && ch <= 'Z') ||
                    (ch >= '0' && ch <= '9')) ? ch : '_';
    }
    /* A stable two-character base-36 fingerprint avoids the old universal
       ~1 alias, which rejected otherwise distinct long names sharing a prefix. */
    uint32_t fingerprint = 2166136261u;
    for (size_t i = 0u; i < length; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
        fingerprint = (fingerprint ^ ch) * 16777619u;
    }
    fingerprint %= 1296u;
    alias[5] = '~';
    alias[6] = (uint8_t)('0' + (fingerprint / 36u));
    alias[7] = (uint8_t)('0' + (fingerprint % 36u));
    if (alias[6] > '9') alias[6] = (uint8_t)('A' + alias[6] - '0' - 10u);
    if (alias[7] > '9') alias[7] = (uint8_t)('A' + alias[7] - '0' - 10u);
    if (extension_start < length) {
        size_t extension_length = length - extension_start - 1u;
        if (!extension_length) return 0;
        if (extension_length > 3u) extension_length = 3u;
        for (size_t i = 0u; i < extension_length; ++i) {
            unsigned char ch = (unsigned char)name[extension_start + 1u + i];
            if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
            alias[8u + i] = ((ch >= 'A' && ch <= 'Z') ||
                             (ch >= '0' && ch <= '9')) ? ch : '_';
        }
    }
    return 1;
}

static int fat32_create_file_lfn13_at(fat32_fs_t *fs,
                                          uint32_t directory_cluster,
                                          const char *name,
                                          fat32_dirent_t *created) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !created || !name)
        return 0;

    size_t name_length = 0u;
    while (name_length < FAT32_NAME_MAX && name[name_length]) {
        unsigned char ch = (unsigned char)name[name_length];
        if (ch < 0x20u || ch > 0x7Eu || ch == '/' || ch == '\\' ||
            ch == ':' || ch == '*' || ch == '?' || ch == '"' ||
            ch == '<' || ch == '>' || ch == '|')
            return 0;
        ++name_length;
    }
    if (!name_length || name[name_length] ||
        name[name_length - 1u] == ' ' || name[name_length - 1u] == '.' ||
        fat32_encode_short_name(name, (uint8_t[11]){0}))
        return 0;

    const size_t lfn_count = (name_length + 12u) / 13u;
    const size_t needed_slots = lfn_count + 1u;
    if (directory_cluster < 2u || directory_cluster > fs->max_cluster ||
        !fat32_next_cluster(fs, directory_cluster))
        return 0;

    uint8_t alias[11];
    if (!fat32_encode_lfn_alias(name, name_length, alias)) return 0;
    uint64_t slot_lba[22] = {0u};
    uint16_t slot_offset[22] = {0u};
    size_t free_count = 0u;
    int end_marker_seen = 0;
    uint32_t cluster = directory_cluster;
    uint32_t slow = cluster, fast = cluster;
    uint32_t tail_cluster = 0u;
    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));

    for (uint32_t hops = 0; hops < fs->cluster_count; ++hops) {
        uint64_t first_lba = 0u;
        if (!cluster_lba(fs, cluster, &first_lba)) return 0;
        for (uint32_t si = 0; si < fs->sectors_per_cluster; ++si) {
            if (!blockdev_read(fs->device, first_lba + si, 1u, sector))
                return 0;
            for (size_t offset = 0; offset < FAT32_SECTOR_SIZE;
                 offset += 32u) {
                const uint8_t *entry = sector + offset;
                int free_slot = end_marker_seen || entry[0] == 0u ||
                                entry[0] == 0xE5u;
                if (entry[0] == 0u) end_marker_seen = 1;
                if (free_slot) {
                    if (free_count < needed_slots) {
                        slot_lba[free_count] = first_lba + si;
                        slot_offset[free_count] = (uint16_t)offset;
                        ++free_count;
                    }
                    if (free_count == needed_slots) goto lfn_existing_slots;
                    continue;
                }
                free_count = 0u;
                if (entry[11] == 0x0Fu || (entry[11] & 0x08u))
                    continue;
                size_t i = 0u;
                while (i < sizeof(alias) && entry[i] == alias[i]) ++i;
                if (i == sizeof(alias)) return 0;
            }
        }
        {
            int status = advance_chain(fs, &cluster, &slow, &fast);
            if (status == 0) {
                tail_cluster = cluster;
                break;
            }
            if (status < 0) return 0;
        }
    }

    goto lfn_append_and_write;

lfn_existing_slots:
    tail_cluster = 0u;

lfn_append_and_write:
    /* If no existing contiguous run is large enough, append zeroed clusters. */
    if (free_count < needed_slots && !tail_cluster) return 0;
    {
        uint32_t allocated[22] = {0u};
        size_t allocated_count = 0u;
        uint32_t previous_tail = tail_cluster;
        while (free_count < needed_slots) {
            uint32_t added = 0u;
            if (!fat32_allocate_cluster(fs, &added)) goto lfn_extend_failed;
            if (!fat32_write_fat_entry(fs, previous_tail, added)) {
                (void)fat32_write_fat_entry(fs, added, 0u);
                goto lfn_extend_failed;
            }
            allocated[allocated_count++] = added;
            uint64_t added_lba = 0u;
            if (!cluster_lba(fs, added, &added_lba)) goto lfn_extend_failed;
            for (uint32_t si = 0; si < fs->sectors_per_cluster &&
                 free_count < needed_slots; ++si) {
                for (uint16_t offset = 0u;
                     offset < FAT32_SECTOR_SIZE && free_count < needed_slots;
                     offset = (uint16_t)(offset + 32u)) {
                    slot_lba[free_count] = added_lba + si;
                    slot_offset[free_count] = offset;
                    ++free_count;
                }
            }
            previous_tail = added;
        }

        static const uint8_t offsets[13] = {
            1u, 3u, 5u, 7u, 9u, 14u, 16u,
            18u, 20u, 22u, 24u, 28u, 30u
        };
        uint8_t short_entry[32] = {0};
        copy_bytes(short_entry, alias, sizeof(alias));
        short_entry[11] = 0x20u;

        size_t written_slots = 0u;
        for (size_t slot = 0u; slot < lfn_count; ++slot) {
            uint8_t sequence = (uint8_t)(lfn_count - slot);
            uint8_t lfn[32];
            for (size_t i = 0; i < sizeof(lfn); ++i) lfn[i] = 0xFFu;
            lfn[0] = (uint8_t)(sequence | (slot == 0u ? 0x40u : 0u));
            lfn[11] = 0x0Fu;
            lfn[12] = 0u;
            lfn[13] = short_name_checksum(alias);
            lfn[26] = 0u;
            lfn[27] = 0u;
            for (size_t i = 0u; i < 13u; ++i) {
                size_t position = (size_t)(sequence - 1u) * 13u + i;
                uint16_t value = position < name_length
                    ? (uint8_t)name[position]
                    : (position == name_length ? 0u : 0xFFFFu);
                lfn[offsets[i]] = (uint8_t)value;
                lfn[offsets[i] + 1u] = (uint8_t)(value >> 8);
            }
            if (!fat32_write_directory_slot(fs, slot_lba[slot],
                                            slot_offset[slot], lfn))
                goto lfn_write_failed;
            ++written_slots;
        }
        if (!fat32_write_directory_slot(fs, slot_lba[lfn_count],
                                        slot_offset[lfn_count], short_entry))
            goto lfn_write_failed;
        ++written_slots;

        for (size_t i = 0u; i < name_length; ++i) created->name[i] = name[i];
        created->name[name_length] = 0;
        created->attributes = 0x20u;
        created->first_cluster = 0u;
        created->size = 0u;
        created->directory_sector = slot_lba[lfn_count];
        created->directory_offset = slot_offset[lfn_count];
        created->parent_cluster = directory_cluster;
        return 1;

lfn_write_failed:
        for (size_t i = 0u; i < written_slots; ++i)
            fat32_delete_directory_slot(fs, slot_lba[i], slot_offset[i]);
lfn_extend_failed:
        if (allocated_count) {
            (void)fat32_write_fat_entry(fs, tail_cluster, 0x0FFFFFFFu);
            for (size_t i = 0u; i < allocated_count; ++i)
                (void)fat32_write_fat_entry(fs, allocated[i], 0u);
        }
        return 0;
    }

}
int fat32_create_file_lfn13(fat32_fs_t *fs,
                            const fat32_dirent_t *directory,
                            const char *name, fat32_dirent_t *created) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !created || !name)
        return 0;
    uint32_t directory_cluster = fs->root_cluster;
    if (directory) {
        if (!(directory->attributes & 0x10u) ||
            (directory->attributes & 0x08u) ||
            directory->first_cluster < 2u ||
            directory->first_cluster > fs->max_cluster ||
            directory->directory_offset > FAT32_SECTOR_SIZE - 32u ||
            (directory->directory_offset % 32u) != 0u ||
            directory->directory_sector < fs->first_data_sector ||
            directory->directory_sector >= fs->total_sectors)
            return 0;
        uint8_t parent_sector[FAT32_SECTOR_SIZE]
            __attribute__((aligned(2)));
        if (!blockdev_read(fs->device, directory->directory_sector, 1u,
                           parent_sector) ||
            !fat32_directory_entry_matches(parent_sector, directory))
            return 0;
        directory_cluster = directory->first_cluster;
    }
    return fat32_create_file_lfn13_at(fs, directory_cluster, name, created);
}

static int fat32_encode_short_name(const char *name, uint8_t output[11]) {
    if (!name || !output || !*name || name[0] == '.' || name[0] == ' ')
        return 0;
    for (size_t i = 0; i < 11u; ++i) output[i] = ' ';
    size_t base = 0u, extension = 0u;
    int in_extension = 0;
    for (size_t i = 0; name[i]; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (ch == '.') {
            if (in_extension || !base) return 0;
            in_extension = 1;
            continue;
        }
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
              ch == '_' || ch == '-'))
            return 0;
        if (!in_extension) {
            if (base >= 8u) return 0;
            output[base++] = ch;
        } else {
            if (extension >= 3u) return 0;
            output[8u + extension++] = ch;
        }
    }
    return base != 0u && (!in_extension || extension != 0u);
}

int fat32_create_file(fat32_fs_t *fs,
                      const fat32_dirent_t *directory,
                      const char *name, fat32_dirent_t *created) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !created)
        return 0;

    uint32_t directory_cluster = fs->root_cluster;
    if (directory) {
        if (!(directory->attributes & 0x10u) ||
            (directory->attributes & 0x08u) ||
            directory->first_cluster < 2u ||
            directory->first_cluster > fs->max_cluster ||
            directory->directory_offset > FAT32_SECTOR_SIZE - 32u ||
            (directory->directory_offset % 32u) != 0u ||
            directory->directory_sector < fs->first_data_sector ||
            directory->directory_sector >= fs->total_sectors)
            return 0;
        uint8_t parent_sector[FAT32_SECTOR_SIZE]
            __attribute__((aligned(2)));
        if (!blockdev_read(fs->device, directory->directory_sector, 1u,
                           parent_sector) ||
            !fat32_directory_entry_matches(parent_sector, directory))
            return 0;
        directory_cluster = directory->first_cluster;
    }
    if (directory_cluster < 2u || directory_cluster > fs->max_cluster)
        return 0;

    /* Never write into a directory cluster that the FAT marks free or bad. */
    if (!fat32_next_cluster(fs, directory_cluster)) return 0;
    uint8_t short_name[11];
    if (!fat32_encode_short_name(name, short_name)) return 0;
    uint32_t cluster = directory_cluster;
    uint32_t slow = cluster, fast = cluster;
    uint32_t tail_cluster = 0u;
    uint64_t free_sector = 0u;
    uint16_t free_offset = 0u;
    int have_free_slot = 0;
    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));

    for (uint32_t hops = 0; hops < fs->cluster_count; ++hops) {
        uint64_t first_lba = 0u;
        if (!cluster_lba(fs, cluster, &first_lba)) return 0;
        for (uint32_t si = 0; si < fs->sectors_per_cluster; ++si) {
            if (!blockdev_read(fs->device, first_lba + si, 1u, sector))
                return 0;
            for (size_t offset = 0; offset < FAT32_SECTOR_SIZE;
                 offset += 32u) {
                const uint8_t *entry = sector + offset;
                if (entry[0] == 0u) {
                    if (!have_free_slot) {
                        free_sector = first_lba + si;
                        free_offset = (uint16_t)offset;
                        have_free_slot = 1;
                    }
                    goto directory_scan_complete;
                }
                if (entry[0] == 0xE5u) {
                    if (!have_free_slot) {
                        free_sector = first_lba + si;
                        free_offset = (uint16_t)offset;
                        have_free_slot = 1;
                    }
                    continue;
                }
                if (entry[11] == 0x0Fu || (entry[11] & 0x08u))
                    continue;
                size_t i = 0u;
                while (i < sizeof(short_name) &&
                       entry[i] == short_name[i]) ++i;
                if (i == sizeof(short_name)) return 0;
            }
        }
        {
            int status = advance_chain(fs, &cluster, &slow, &fast);
            if (status == 0) {
                tail_cluster = cluster;
                break;
            }
            if (status < 0) return 0;
        }
    }

directory_scan_complete:
    ;
    uint32_t extension_cluster = 0u;
    int extended_directory = 0;
    if (!have_free_slot) {
        if (!tail_cluster ||
            !fat32_allocate_cluster(fs, &extension_cluster))
            return 0;
        if (!fat32_write_fat_entry(fs, tail_cluster, extension_cluster)) {
            (void)fat32_write_fat_entry(fs, extension_cluster, 0u);
            return 0;
        }
        if (!cluster_lba(fs, extension_cluster, &free_sector)) {
            (void)fat32_write_fat_entry(fs, tail_cluster, 0x0FFFFFFFu);
            (void)fat32_write_fat_entry(fs, extension_cluster, 0u);
            return 0;
        }
        free_offset = 0u;
        have_free_slot = 1;
        extended_directory = 1;
    }
    if (!blockdev_read(fs->device, free_sector, 1u, sector)) {
        if (extended_directory) {
            (void)fat32_write_fat_entry(fs, tail_cluster, 0x0FFFFFFFu);
            (void)fat32_write_fat_entry(fs, extension_cluster, 0u);
        }
        return 0;
    }
    uint8_t original[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    copy_bytes(original, sector, sizeof(original));
    uint8_t *entry = sector + free_offset;
    for (size_t i = 0; i < 32u; ++i) entry[i] = 0u;
    copy_bytes(entry, short_name, sizeof(short_name));
    entry[11] = 0x20u;
    if (!blockdev_write(fs->device, free_sector, 1u, sector) ||
        !blockdev_flush(fs->device)) {
        (void)blockdev_write(fs->device, free_sector, 1u, original);
        (void)blockdev_flush(fs->device);
        if (extended_directory) {
            (void)fat32_write_fat_entry(fs, tail_cluster, 0x0FFFFFFFu);
            (void)fat32_write_fat_entry(fs, extension_cluster, 0u);
        }
        return 0;
    }

    size_t name_length = 0u;
    while (name[name_length] && name_length < FAT32_NAME_MAX) {
        unsigned char ch = (unsigned char)name[name_length];
        created->name[name_length] =
            (char)((ch >= 'a' && ch <= 'z') ? ch - 'a' + 'A' : ch);
        ++name_length;
    }
    if (name[name_length]) return 0;
    created->name[name_length] = 0;
    created->attributes = 0x20u;
    created->first_cluster = 0u;
    created->size = 0u;
    created->directory_sector = free_sector;
    created->directory_offset = free_offset;
    created->parent_cluster = directory_cluster;
    return 1;
}
static int fat32_directory_entry_matches(const uint8_t *sector,
                                           const fat32_dirent_t *file);

int fat32_read_file(fat32_fs_t *fs, const fat32_dirent_t *file,
                    uint64_t offset, void *buffer, size_t length) {
    if (!fs || !fs->mounted || !file || (length && !buffer) ||
        offset > file->size || (uint64_t)length > file->size - offset ||
        (file->attributes & (0x08u | 0x10u)) ||
        file->directory_offset > FAT32_SECTOR_SIZE - 32u ||
        (file->directory_offset % 32u) != 0u ||
        file->directory_sector < fs->first_data_sector ||
        file->directory_sector >= fs->total_sectors)
        return 0;

    /* Validate the directory handle before reading a possibly stale cluster. */
    uint8_t directory_sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, file->directory_sector, 1u,
                       directory_sector) ||
        !fat32_directory_entry_matches(directory_sector, file))
        return 0;
    if (file->first_cluster != 0u &&
        (file->first_cluster < 2u || file->first_cluster > fs->max_cluster))
        return 0;
    if (file->size && file->first_cluster == 0u) return 0;
    if (!length) return 1;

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


static int fat32_directory_entry_matches(const uint8_t *sector,
                                           const fat32_dirent_t *file) {
    if (!sector || !file) return 0;
    const uint8_t *entry = sector + file->directory_offset;
    if (entry[0] == 0u || entry[0] == 0xE5u ||
        entry[11] != file->attributes)
        return 0;
    uint32_t first_cluster = ((uint32_t)read_le16(entry + 20u) << 16) |
                            read_le16(entry + 26u);
    return first_cluster == file->first_cluster &&
           read_le32(entry + 28u) == file->size;
}

/*
 * Safe first-stage FAT32 writes: update an existing regular file only when
 * its current cluster chain already has enough capacity. No cluster
 * allocation, directory creation, or chain extension is performed here.
 */
static int fat32_release_cluster_chain(fat32_fs_t *fs, uint32_t first) {
    uint32_t cluster = first;
    for (uint32_t hops = 0; hops < fs->cluster_count; ++hops) {
        uint32_t next = 0u;
        if (!fat32_read_fat_entry(fs, cluster, &next)) return 0;
        if (!fat32_write_fat_entry(fs, cluster, 0u)) return 0;
        if (next >= FAT32_EOC_MIN) return 1;
        if (next < 2u || next > fs->max_cluster) return 0;
        cluster = next;
    }
    return 0;
}

int fat32_copy_file(fat32_fs_t *source_fs,
                    const fat32_dirent_t *source,
                    fat32_fs_t *destination_fs,
                    const fat32_dirent_t *destination_directory,
                    const char *destination_name,
                    fat32_dirent_t *created) {
    if (!source_fs || !source_fs->mounted || !source_fs->device ||
        !destination_fs || !destination_fs->mounted ||
        !destination_fs->device || !destination_fs->device->write ||
        !destination_fs->device->flush || !source || !destination_name ||
        !created || (source->attributes & (0x08u | 0x10u)) ||
        source->directory_offset > FAT32_SECTOR_SIZE - 32u ||
        (source->directory_offset % 32u) != 0u ||
        source->directory_sector < source_fs->first_data_sector ||
        source->directory_sector >= source_fs->total_sectors ||
        (source->size && (source->first_cluster < 2u ||
                          source->first_cluster > source_fs->max_cluster)))
        return 0;

    uint8_t source_directory_sector[FAT32_SECTOR_SIZE]
        __attribute__((aligned(2)));
    if (!blockdev_read(source_fs->device, source->directory_sector, 1u,
                       source_directory_sector) ||
        !fat32_directory_entry_matches(source_directory_sector, source))
        return 0;

    uint8_t short_name[11];
    int is_short_name = fat32_encode_short_name(destination_name, short_name);
    int create_ok = is_short_name
        ? fat32_create_file(destination_fs, destination_directory,
                            destination_name, created)
        : fat32_create_file_lfn13(destination_fs, destination_directory,
                                  destination_name, created);
    if (!create_ok) return 0;

    uint32_t first_destination_cluster = 0u;
    uint32_t previous_destination_cluster = 0u;
    uint32_t source_cluster = source->first_cluster;
    uint32_t source_sector_in_cluster = 0u;
    uint32_t destination_sector_in_cluster = 0u;
    uint32_t source_hops = 0u;
    uint64_t remaining = source->size;
    uint8_t sector_buffer[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));

    while (remaining) {
        if (!source_cluster || source_cluster < 2u ||
            source_cluster > source_fs->max_cluster ||
            source_hops >= source_fs->cluster_count)
            goto copy_failed;

        if (!first_destination_cluster ||
            destination_sector_in_cluster >=
                destination_fs->sectors_per_cluster) {
            uint32_t new_cluster = 0u;
            if (!fat32_allocate_cluster(destination_fs, &new_cluster))
                goto copy_failed;
            if (!first_destination_cluster) {
                first_destination_cluster = new_cluster;
            } else if (!fat32_write_fat_entry(destination_fs,
                                               previous_destination_cluster,
                                               new_cluster)) {
                (void)fat32_write_fat_entry(destination_fs, new_cluster, 0u);
                goto copy_failed;
            }
            previous_destination_cluster = new_cluster;
            destination_sector_in_cluster = 0u;
        }

        if (source_sector_in_cluster >= source_fs->sectors_per_cluster) {
            uint32_t next_source = 0u;
            if (!fat32_read_fat_entry(source_fs, source_cluster,
                                      &next_source) ||
                next_source < 2u || next_source > source_fs->max_cluster)
                goto copy_failed;
            source_cluster = next_source;
            source_sector_in_cluster = 0u;
            ++source_hops;
        }

        uint64_t source_lba = 0u, destination_lba = 0u;
        if (!cluster_lba(source_fs, source_cluster, &source_lba) ||
            !cluster_lba(destination_fs, previous_destination_cluster,
                         &destination_lba) ||
            !blockdev_read(source_fs->device,
                           source_lba + source_sector_in_cluster, 1u,
                           sector_buffer) ||
            !blockdev_write(destination_fs->device,
                            destination_lba + destination_sector_in_cluster,
                            1u, sector_buffer))
            goto copy_failed;

        uint64_t copied = remaining < FAT32_SECTOR_SIZE
            ? remaining : FAT32_SECTOR_SIZE;
        remaining -= copied;
        ++source_sector_in_cluster;
        ++destination_sector_in_cluster;
    }

    if (!blockdev_flush(destination_fs->device)) goto copy_failed;

    {
        uint8_t destination_sector[FAT32_SECTOR_SIZE]
            __attribute__((aligned(2)));
        uint8_t original_destination_sector[FAT32_SECTOR_SIZE]
            __attribute__((aligned(2)));
        if (!blockdev_read(destination_fs->device, created->directory_sector,
                           1u, destination_sector) ||
            !fat32_directory_entry_matches(destination_sector, created))
            goto copy_failed;
        copy_bytes(original_destination_sector, destination_sector,
                   sizeof(original_destination_sector));
        uint8_t *raw = destination_sector + created->directory_offset;
        fat32_set_entry_cluster(raw, first_destination_cluster);
        raw[28] = (uint8_t)source->size;
        raw[29] = (uint8_t)(source->size >> 8);
        raw[30] = (uint8_t)(source->size >> 16);
        raw[31] = (uint8_t)(source->size >> 24);
        if (!blockdev_write(destination_fs->device, created->directory_sector,
                            1u, destination_sector) ||
            !blockdev_flush(destination_fs->device)) {
            (void)blockdev_write(destination_fs->device,
                                 created->directory_sector, 1u,
                                 original_destination_sector);
            (void)blockdev_flush(destination_fs->device);
            goto copy_failed;
        }
    }

    created->first_cluster = first_destination_cluster;
    created->size = source->size;
    return 1;

copy_failed:
    if (first_destination_cluster)
        (void)fat32_release_cluster_chain(destination_fs,
                                           first_destination_cluster);
    (void)fat32_mark_entry_deleted(destination_fs, created);
    return 0;
}

int fat32_delete_file(fat32_fs_t *fs, const fat32_dirent_t *file) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !file || (file->attributes & (0x01u | 0x08u | 0x10u)) ||
        file->directory_offset > FAT32_SECTOR_SIZE - 32u ||
        (file->directory_offset % 32u) != 0u ||
        file->directory_sector < fs->first_data_sector ||
        file->directory_sector >= fs->total_sectors ||
        (file->first_cluster &&
         (file->first_cluster < 2u || file->first_cluster > fs->max_cluster)))
        return 0;

    if (!fat32_mark_entry_deleted(fs, file)) return 0;
    if (file->first_cluster)
        return fat32_release_cluster_chain(fs, file->first_cluster);
    return 1;
}

int fat32_delete_empty_directory(fat32_fs_t *fs,
                                 const fat32_dirent_t *directory) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !fs->device->flush || !directory ||
        !(directory->attributes & 0x10u) ||
        (directory->attributes & (0x01u | 0x08u)) ||
        directory->first_cluster < 2u ||
        directory->first_cluster > fs->max_cluster ||
        directory->first_cluster == fs->root_cluster ||
        directory->directory_offset > FAT32_SECTOR_SIZE - 32u ||
        (directory->directory_offset % 32u) != 0u ||
        directory->directory_sector < fs->first_data_sector ||
        directory->directory_sector >= fs->total_sectors)
        return 0;

    /* FAT directory enumeration omits only the mandatory dot entries.
     * Any other visible entry, including hidden/system files, blocks removal.
     */
    fat32_dirent_t children[2];
    size_t child_count = 0u;
    if (!fat32_list_directory(fs, directory->first_cluster,
                              children, 2u, &child_count) ||
        child_count != 0u)
        return 0;

    if (!fat32_mark_entry_deleted(fs, directory)) return 0;
    return fat32_release_cluster_chain(fs, directory->first_cluster);
}

static int fat32_names_equal_ascii(const char *left, const char *right) {
    if (!left || !right) return 0;
    size_t i = 0u;
    while (left[i] && right[i]) {
        unsigned char a = (unsigned char)left[i];
        unsigned char b = (unsigned char)right[i];
        if (a >= 'a' && a <= 'z') a = (unsigned char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (unsigned char)(b - 'a' + 'A');
        if (a != b) return 0;
        ++i;
    }
    return left[i] == 0 && right[i] == 0;
}

static int fat32_delete_directory_recursive_internal(
    fat32_fs_t *fs, const fat32_dirent_t *directory, uint32_t depth) {
    if (!fs || !directory || depth >= 8u ||
        !(directory->attributes & 0x10u) ||
        (directory->attributes & 0x08u) ||
        directory->first_cluster < 2u ||
        directory->first_cluster > fs->max_cluster ||
        directory->first_cluster == fs->root_cluster)
        return 0;

    for (;;) {
        fat32_dirent_t entries[2];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(fs, directory->first_cluster, 0u,
                                       entries, 2u, &count, &has_more))
            return 0;
        (void)has_more;
        if (!count) break;
        if (entries[0].attributes & 0x10u) {
            if (!fat32_delete_directory_recursive_internal(
                    fs, &entries[0], depth + 1u))
                return 0;
        } else if (!fat32_delete_file(fs, &entries[0])) {
            return 0;
        }
    }
    return fat32_delete_empty_directory(fs, directory);
}

static int fat32_directory_tree_can_delete(fat32_fs_t *fs,
                                            const fat32_dirent_t *directory,
                                            uint32_t depth) {
    if (!fs || !directory || depth >= 8u ||
        !(directory->attributes & 0x10u) ||
        (directory->attributes & (0x01u | 0x08u)) ||
        directory->first_cluster < 2u ||
        directory->first_cluster > fs->max_cluster ||
        directory->first_cluster == fs->root_cluster)
        return 0;
    size_t start = 0u;
    for (;;) {
        fat32_dirent_t entries[2];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(fs, directory->first_cluster, start,
                                       entries, 2u, &count, &has_more))
            return 0;
        for (size_t i = 0u; i < count; ++i) {
            if (entries[i].attributes & 0x10u) {
                if (!fat32_directory_tree_can_delete(fs, &entries[i],
                                                     depth + 1u))
                    return 0;
            } else if (entries[i].attributes & (0x01u | 0x08u)) {
                return 0;
            }
        }
        if (!has_more) return 1;
        if (!count) return 0;
        start += count;
    }
}

int fat32_delete_directory_recursive(fat32_fs_t *fs,
                                     const fat32_dirent_t *directory) {
    if (!fat32_directory_tree_can_delete(fs, directory, 0u)) return 0;
    return fat32_delete_directory_recursive_internal(fs, directory, 0u);
}

static int fat32_directory_contains_cluster(fat32_fs_t *fs,
                                            const fat32_dirent_t *directory,
                                            uint32_t target_cluster,
                                            uint32_t depth) {
    if (!directory || depth >= 8u) return 1;
    if (directory->first_cluster == target_cluster) return 1;
    size_t start = 0u;
    for (;;) {
        fat32_dirent_t entries[4];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(fs, directory->first_cluster, start,
                                       entries, 4u, &count, &has_more))
            return 1;
        for (size_t i = 0u; i < count; ++i) {
            if (!(entries[i].attributes & 0x10u)) continue;
            if (entries[i].first_cluster == target_cluster) return 1;
            if (fat32_directory_contains_cluster(fs, &entries[i],
                                                 target_cluster, depth + 1u))
                return 1;
        }
        if (!has_more) return 0;
        if (!count) return 1;
        start += count;
    }
}

static int fat32_copy_directory_recursive_internal(
    fat32_fs_t *source_fs, const fat32_dirent_t *source_directory,
    fat32_fs_t *destination_fs,
    const fat32_dirent_t *destination_parent,
    const char *destination_name, fat32_dirent_t *created,
    uint32_t depth) {
    if (!source_fs || !destination_fs || !source_directory ||
        !destination_name || !created || depth >= 8u ||
        !(source_directory->attributes & 0x10u) ||
        (source_directory->attributes & 0x08u) ||
        source_directory->first_cluster < 2u ||
        source_directory->first_cluster > source_fs->max_cluster ||
        source_directory->first_cluster == source_fs->root_cluster)
        return 0;

    if (source_fs == destination_fs && destination_parent &&
        fat32_directory_contains_cluster(source_fs, source_directory,
            destination_parent->first_cluster, 0u))
        return 0;

    uint8_t source_sector[FAT32_SECTOR_SIZE]
        __attribute__((aligned(2)));
    if (!blockdev_read(source_fs->device, source_directory->directory_sector,
                       1u, source_sector) ||
        !fat32_directory_entry_matches(source_sector, source_directory))
        return 0;

    fat32_dirent_t destination_directory;
    if (!fat32_create_directory(destination_fs, destination_parent,
                                destination_name, &destination_directory))
        return 0;

    size_t start = 0u;
    for (;;) {
        fat32_dirent_t entries[4];
        size_t count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(source_fs,
                source_directory->first_cluster, start,
                entries, 4u, &count, &has_more))
            goto copy_directory_failed;

        for (size_t i = 0u; i < count; ++i) {
            if (entries[i].attributes & 0x10u) {
                fat32_dirent_t copied_child;
                if (!fat32_copy_directory_recursive_internal(
                        source_fs, &entries[i], destination_fs,
                        &destination_directory, entries[i].name,
                        &copied_child, depth + 1u))
                    goto copy_directory_failed;
            } else {
                fat32_dirent_t copied_file;
                if (!fat32_copy_file(source_fs, &entries[i], destination_fs,
                                     &destination_directory, entries[i].name,
                                     &copied_file))
                    goto copy_directory_failed;
            }
        }

        start += count;
        if (!has_more) break;
        if (!count) goto copy_directory_failed;
    }

    copy_bytes(created, &destination_directory, sizeof(*created));
    return 1;

copy_directory_failed:
    (void)fat32_delete_directory_recursive_internal(
        destination_fs, &destination_directory, depth);
    return 0;
}

int fat32_copy_directory(fat32_fs_t *source_fs,
                         const fat32_dirent_t *source_directory,
                         fat32_fs_t *destination_fs,
                         const fat32_dirent_t *destination_parent,
                         const char *destination_name,
                         fat32_dirent_t *created) {
    return fat32_copy_directory_recursive_internal(
        source_fs, source_directory, destination_fs, destination_parent,
        destination_name, created, 0u);
}

int fat32_rename_entry(fat32_fs_t *fs, uint32_t parent_cluster,
                       const fat32_dirent_t *entry, const char *new_name) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !fs->device->flush || !entry || !new_name ||
        parent_cluster < 2u || parent_cluster > fs->max_cluster ||
        !fat32_next_cluster(fs, parent_cluster) ||
        (entry->attributes & (0x01u | 0x08u)) ||
        entry->directory_offset > FAT32_SECTOR_SIZE - 32u ||
        (entry->directory_offset % 32u) != 0u ||
        entry->directory_sector < fs->first_data_sector ||
        entry->directory_sector >= fs->total_sectors)
        return 0;

    size_t new_length = 0u;
    while (new_length < FAT32_NAME_MAX && new_name[new_length]) {
        unsigned char ch = (unsigned char)new_name[new_length];
        if (ch < 0x20u || ch > 0x7Eu || ch == '/' || ch == '\\' ||
            ch == ':' || ch == '*' || ch == '?' || ch == '"' ||
            ch == '<' || ch == '>' || ch == '|')
            return 0;
        ++new_length;
    }
    if (!new_length || new_name[new_length] ||
        new_name[new_length - 1u] == ' ' || new_name[new_length - 1u] == '.')
        return 0;

    uint8_t replacement[11];
    int short_rename = fat32_encode_short_name(new_name, replacement);
    size_t new_lfn_count = short_rename ? 0u : (new_length + 12u) / 13u;

    /* Reject case-insensitive duplicate visible names before touching disk. */
    size_t page_start = 0u;
    for (;;) {
        fat32_dirent_t page[16];
        size_t page_count = 0u;
        int has_more = 0;
        if (!fat32_list_directory_page(fs, parent_cluster, page_start,
                                       page, 16u, &page_count, &has_more))
            return 0;
        for (size_t i = 0u; i < page_count; ++i) {
            if (page[i].directory_sector == entry->directory_sector &&
                page[i].directory_offset == entry->directory_offset)
                continue;
            if (fat32_names_equal_ascii(page[i].name, new_name)) return 0;
        }
        page_start += page_count;
        if (!has_more) break;
        if (!page_count) return 0;
    }

    uint8_t target_sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, entry->directory_sector, 1u,
                       target_sector) ||
        !fat32_directory_entry_matches(target_sector, entry))
        return 0;

    uint64_t lfn_lba[20] = {0u};
    uint16_t lfn_offset[20] = {0u};
    uint8_t lfn_original[20][32] = {{0u}};
    size_t target_lfn_count = 0u;
    uint32_t cluster = parent_cluster, slow = cluster, fast = cluster;
    uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    uint64_t pending_lba[20] = {0u};
    uint16_t pending_offset[20] = {0u};
    uint8_t pending_raw[20][32] = {{0u}};
    size_t pending_count = 0u;
    int target_seen = 0;

    for (uint32_t hops = 0u; hops < fs->cluster_count; ++hops) {
        uint64_t first_lba = 0u;
        if (!cluster_lba(fs, cluster, &first_lba)) return 0;
        for (uint32_t si = 0u; si < fs->sectors_per_cluster; ++si) {
            if (!blockdev_read(fs->device, first_lba + si, 1u, sector))
                return 0;
            for (size_t offset = 0u; offset < FAT32_SECTOR_SIZE;
                 offset += 32u) {
                const uint8_t *raw = sector + offset;
                if (raw[0] == 0u) goto rename_scan_complete;
                if (raw[0] == 0xE5u) {
                    pending_count = 0u;
                    continue;
                }
                if (raw[11] == 0x0Fu) {
                    if (pending_count < 20u) {
                        pending_lba[pending_count] = first_lba + si;
                        pending_offset[pending_count] = (uint16_t)offset;
                        copy_bytes(pending_raw[pending_count], raw, 32u);
                        ++pending_count;
                    } else {
                        pending_count = 0u;
                    }
                    continue;
                }
                if (raw[11] & 0x08u) {
                    pending_count = 0u;
                    continue;
                }
                if (first_lba + si == entry->directory_sector &&
                    offset == entry->directory_offset) {
                    target_seen = 1;
                    target_lfn_count = pending_count;
                    for (size_t i = 0u; i < pending_count; ++i) {
                        lfn_lba[i] = pending_lba[i];
                        lfn_offset[i] = pending_offset[i];
                        copy_bytes(lfn_original[i], pending_raw[i], 32u);
                    }
                    goto rename_scan_complete;
                }
                pending_count = 0u;
            }
        }
        {
            int status = advance_chain(fs, &cluster, &slow, &fast);
            if (status == 0) break;
            if (status < 0) return 0;
        }
    }

rename_scan_complete:
    if (!target_seen) return 0;

    const uint8_t *short_entry =
        target_sector + entry->directory_offset;
    uint8_t alias[11];
    copy_bytes(alias, short_entry, sizeof(alias));
    uint8_t checksum = short_name_checksum(alias);

    int valid_lfn = target_lfn_count > 0u && target_lfn_count <= 20u;
    for (size_t i = 0u; valid_lfn && i < target_lfn_count; ++i) {
        const uint8_t *raw = lfn_original[i];
        uint8_t sequence = (uint8_t)(target_lfn_count - i);
        uint8_t expected = (uint8_t)(sequence | (i == 0u ? 0x40u : 0u));
        if (raw[0] != expected || raw[11] != 0x0Fu || raw[12] != 0u ||
            raw[13] != checksum || read_le16(raw + 26u) != 0u)
            valid_lfn = 0;
    }
    if (!valid_lfn) target_lfn_count = 0u;

    /* Relocate the short entry when a longer LFN needs more slots. The
       replacement keeps the original cluster chain and metadata. */
    if (!short_rename &&
        (!target_lfn_count || new_lfn_count > target_lfn_count)) {
        fat32_dirent_t relocated;
        if (!fat32_create_file_lfn13_at(fs, parent_cluster, new_name,
                                        &relocated))
            return 0;
        uint8_t relocated_sector[FAT32_SECTOR_SIZE]
            __attribute__((aligned(2)));
        uint8_t original_relocated_sector[FAT32_SECTOR_SIZE]
            __attribute__((aligned(2)));
        if (!blockdev_read(fs->device, relocated.directory_sector, 1u,
                           relocated_sector) ||
            !fat32_directory_entry_matches(relocated_sector, &relocated)) {
            (void)fat32_mark_entry_deleted(fs, &relocated);
            return 0;
        }
        copy_bytes(original_relocated_sector, relocated_sector,
                   sizeof(original_relocated_sector));
        uint8_t *new_short_entry =
            relocated_sector + relocated.directory_offset;
        copy_bytes(new_short_entry + 11u, short_entry + 11u, 21u);
        if (!blockdev_write(fs->device, relocated.directory_sector, 1u,
                            relocated_sector) ||
            !blockdev_flush(fs->device)) {
            (void)blockdev_write(fs->device, relocated.directory_sector, 1u,
                                 original_relocated_sector);
            (void)blockdev_flush(fs->device);
            (void)fat32_mark_entry_deleted(fs, &relocated);
            return 0;
        }

        relocated.attributes = short_entry[11];
        relocated.first_cluster = entry->first_cluster;
        relocated.size = entry->size;
        fat32_dirent_t old_entry;
        copy_bytes(&old_entry, entry, sizeof(old_entry));
        old_entry.parent_cluster = parent_cluster;
        if (!fat32_mark_entry_deleted(fs, &old_entry)) {
            (void)fat32_mark_entry_deleted(fs, &relocated);
            return 0;
        }
        return 1;
    }

    uint8_t original_target[FAT32_SECTOR_SIZE]
        __attribute__((aligned(2)));
    copy_bytes(original_target, target_sector, sizeof(original_target));

    if (short_rename) {
        copy_bytes(target_sector + entry->directory_offset, replacement, 11u);
        if (!blockdev_write(fs->device, entry->directory_sector, 1u,
                            target_sector) ||
            !blockdev_flush(fs->device)) {
            (void)blockdev_write(fs->device, entry->directory_sector, 1u,
                                 original_target);
            (void)blockdev_flush(fs->device);
            return 0;
        }
        for (size_t i = 0u; i < target_lfn_count; ++i) {
            uint8_t deleted[32];
            copy_bytes(deleted, lfn_original[i], sizeof(deleted));
            deleted[0] = 0xE5u;
            if (!fat32_write_directory_slot(fs, lfn_lba[i], lfn_offset[i],
                                            deleted)) {
                (void)blockdev_write(fs->device, entry->directory_sector, 1u,
                                     original_target);
                (void)blockdev_flush(fs->device);
                for (size_t j = 0u; j < i; ++j)
                    (void)fat32_write_directory_slot(fs, lfn_lba[j],
                        lfn_offset[j], lfn_original[j]);
                return 0;
            }
        }
        return 1;
    }

    static const uint8_t offsets[13] = {
        1u, 3u, 5u, 7u, 9u, 14u, 16u,
        18u, 20u, 22u, 24u, 28u, 30u
    };
    for (size_t slot = 0u; slot < new_lfn_count; ++slot) {
        uint8_t sequence = (uint8_t)(new_lfn_count - slot);
        uint8_t lfn[32];
        for (size_t i = 0u; i < sizeof(lfn); ++i) lfn[i] = 0xFFu;
        lfn[0] = (uint8_t)(sequence | (slot == 0u ? 0x40u : 0u));
        lfn[11] = 0x0Fu;
        lfn[12] = 0u;
        lfn[13] = checksum;
        lfn[26] = 0u;
        lfn[27] = 0u;
        for (size_t i = 0u; i < 13u; ++i) {
            size_t position = (size_t)(sequence - 1u) * 13u + i;
            uint16_t value = position < new_length
                ? (uint8_t)new_name[position]
                : (position == new_length ? 0u : 0xFFFFu);
            lfn[offsets[i]] = (uint8_t)value;
            lfn[offsets[i] + 1u] = (uint8_t)(value >> 8);
        }
        if (!fat32_write_directory_slot(fs, lfn_lba[slot],
                                        lfn_offset[slot], lfn))
            goto rename_lfn_rollback;
    }
    for (size_t i = new_lfn_count; i < target_lfn_count; ++i) {
        uint8_t deleted[32];
        copy_bytes(deleted, lfn_original[i], sizeof(deleted));
        deleted[0] = 0xE5u;
        if (!fat32_write_directory_slot(fs, lfn_lba[i], lfn_offset[i],
                                        deleted))
            goto rename_lfn_rollback;
    }
    return 1;

rename_lfn_rollback:
    for (size_t i = 0u; i < target_lfn_count; ++i)
        (void)fat32_write_directory_slot(fs, lfn_lba[i], lfn_offset[i],
                                         lfn_original[i]);
    return 0;
}

int fat32_write_file(fat32_fs_t *fs, const fat32_dirent_t *file,
                     const void *buffer, size_t length) {
    if (!fs || !fs->mounted || !fs->device || !fs->device->write ||
        !file || (length && !buffer) || length > 0xFFFFFFFFu ||
        (file->attributes & (0x01u | 0x08u | 0x10u)) ||
        file->directory_offset > FAT32_SECTOR_SIZE - 32u ||
        (file->directory_offset % 32u) != 0u ||
        file->directory_sector < fs->first_data_sector ||
        file->directory_sector >= fs->total_sectors)
        return 0;
    if (file->first_cluster != 0u &&
        (file->first_cluster < 2u ||
         file->first_cluster > fs->max_cluster))
        return 0;
    if (file->size && file->first_cluster == 0u) return 0;

    uint8_t directory_sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!blockdev_read(fs->device, file->directory_sector, 1u,
                       directory_sector) ||
        !fat32_directory_entry_matches(directory_sector, file))
        return 0;
    uint8_t original_directory_sector[FAT32_SECTOR_SIZE]
        __attribute__((aligned(2)));
    copy_bytes(original_directory_sector, directory_sector,
               sizeof(original_directory_sector));

    uint64_t cluster_bytes =
        (uint64_t)fs->sectors_per_cluster * FAT32_SECTOR_SIZE;
    uint64_t needed_clusters = length
        ? ((uint64_t)length + cluster_bytes - 1u) / cluster_bytes : 0u;
    if (needed_clusters > fs->cluster_count) return 0;

    uint64_t chain_clusters = 0u;
    uint32_t tail_cluster = 0u;
    uint32_t cluster = file->first_cluster;
    uint32_t slow = cluster, fast = cluster;
    if (cluster) {
        for (; chain_clusters < fs->cluster_count; ++chain_clusters) {
            uint32_t next = fat32_next_cluster(fs, cluster);
            if (next == 0xFFFFFFFFu) {
                ++chain_clusters;
                tail_cluster = cluster;
                break;
            }
            if (!next || chain_clusters + 1u >= fs->cluster_count)
                return 0;
            int status = advance_chain(fs, &cluster, &slow, &fast);
            if (status != 1) return 0;
        }
    }
    if (needed_clusters <= chain_clusters &&
        needed_clusters > 0u && !tail_cluster)
        return 0;

    uint32_t new_first = 0u, new_last = 0u;
    for (uint64_t i = chain_clusters; i < needed_clusters; ++i) {
        uint32_t allocated = 0u;
        if (!fat32_allocate_cluster(fs, &allocated)) {
            if (new_first) fat32_release_cluster_chain(fs, new_first);
            return 0;
        }
        if (!new_first) {
            new_first = allocated;
        } else if (!fat32_write_fat_entry(fs, new_last, allocated)) {
            (void)fat32_write_fat_entry(fs, allocated, 0u);
            fat32_release_cluster_chain(fs, new_first);
            return 0;
        }
        new_last = allocated;
    }
    int tail_linked = 0;
    if (new_first && tail_cluster) {
        if (!fat32_write_fat_entry(fs, tail_cluster, new_first)) {
            fat32_release_cluster_chain(fs, new_first);
            return 0;
        }
        tail_linked = 1;
    }

    uint32_t data_first = file->first_cluster ? file->first_cluster : new_first;
    const uint8_t *input = (const uint8_t *)buffer;
    size_t written = 0u;
    cluster = data_first;
    slow = fast = cluster;
    for (uint64_t ci = 0; ci < needed_clusters; ++ci) {
        uint64_t first_lba = 0u;
        if (!cluster_lba(fs, cluster, &first_lba)) goto write_failed;
        for (uint32_t si = 0; si < fs->sectors_per_cluster &&
             written < length; ++si) {
            size_t chunk = length - written;
            if (chunk > FAT32_SECTOR_SIZE) chunk = FAT32_SECTOR_SIZE;
            uint8_t sector[FAT32_SECTOR_SIZE] __attribute__((aligned(2)));
            if (chunk != FAT32_SECTOR_SIZE &&
                !blockdev_read(fs->device, first_lba + si, 1u, sector))
                goto write_failed;
            copy_bytes(sector, input + written, chunk);
            if (!blockdev_write(fs->device, first_lba + si, 1u, sector))
                goto write_failed;
            written += chunk;
        }
        if (written < length) {
            int status = advance_chain(fs, &cluster, &slow, &fast);
            if (status != 1) goto write_failed;
        }
    }
    if (written != length || !blockdev_flush(fs->device))
        goto write_failed;

    if (!blockdev_read(fs->device, file->directory_sector, 1u,
                       directory_sector) ||
        !fat32_directory_entry_matches(directory_sector, file))
        goto write_failed;
    uint32_t published_first = file->first_cluster
        ? file->first_cluster : new_first;
    directory_sector[file->directory_offset + 20u] =
        (uint8_t)(published_first >> 16);
    directory_sector[file->directory_offset + 21u] =
        (uint8_t)(published_first >> 24);
    directory_sector[file->directory_offset + 26u] =
        (uint8_t)published_first;
    directory_sector[file->directory_offset + 27u] =
        (uint8_t)(published_first >> 8);
    directory_sector[file->directory_offset + 28u] = (uint8_t)length;
    directory_sector[file->directory_offset + 29u] = (uint8_t)(length >> 8);
    directory_sector[file->directory_offset + 30u] = (uint8_t)(length >> 16);
    directory_sector[file->directory_offset + 31u] = (uint8_t)(length >> 24);
    if (!blockdev_write(fs->device, file->directory_sector, 1u,
                        directory_sector) ||
        !blockdev_flush(fs->device)) {
        /* Only release new clusters after the old directory entry is known
         * to be intact or has been successfully restored. */
        if (blockdev_read(fs->device, file->directory_sector, 1u,
                          directory_sector) &&
            fat32_directory_entry_matches(directory_sector, file))
            goto write_failed;
        if (blockdev_write(fs->device, file->directory_sector, 1u,
                           original_directory_sector) &&
            blockdev_flush(fs->device))
            goto write_failed;
        return 0; /* Preserve possibly-referenced clusters on uncertain media. */
    }
    return 1;

write_failed:
    if (tail_linked && tail_cluster)
        (void)fat32_write_fat_entry(fs, tail_cluster, 0x0FFFFFFFu);
    if (new_first) fat32_release_cluster_chain(fs, new_first);
    return 0;
}
