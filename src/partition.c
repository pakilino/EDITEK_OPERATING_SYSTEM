#include "partition.h"

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

#define GPT_MAX_ENTRIES 128u
#define GPT_ENTRY_SIZE 128u
#define GPT_MAX_BYTES (GPT_MAX_ENTRIES * GPT_ENTRY_SIZE)

static uint8_t gpt_entries[GPT_MAX_BYTES] __attribute__((aligned(2)));

static uint64_t read_le64(const uint8_t *p) {
    return (uint64_t)read_le32(p) | ((uint64_t)read_le32(p + 4) << 32);
}

static uint32_t crc32_bytes(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

static int gpt_signature(const uint8_t *sector) {
    static const uint8_t signature[8] = {'E','F','I',' ','P','A','R','T'};
    for (size_t i = 0; i < sizeof(signature); ++i)
        if (sector[i] != signature[i]) return 0;
    return 1;
}

static void clear_partitions(mbr_partition_t *partitions, size_t capacity,
                             size_t maximum) {
    size_t count = capacity < maximum ? capacity : maximum;
    for (size_t i = 0; i < count; ++i) {
        partitions[i].type = 0;
        partitions[i].start_lba = 0;
        partitions[i].sector_count = 0;
    }
}

static size_t scan_gpt(block_device_t *disk, const uint8_t *header_sector,
                       uint64_t header_lba, mbr_partition_t *partitions,
                       size_t capacity) {
    mbr_partition_t discovered[GPT_MAX_ENTRIES];
    size_t found = 0;
    clear_partitions(partitions, capacity, GPT_MAX_ENTRIES);
    uint8_t header_copy[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    for (size_t i = 0; i < sizeof(header_copy); ++i) header_copy[i] = header_sector[i];

    uint32_t header_size = read_le32(header_copy + 12);
    uint32_t expected_header_crc = read_le32(header_copy + 16);
    uint64_t current_lba = read_le64(header_copy + 24);
    uint64_t backup_lba = read_le64(header_copy + 32);
    uint64_t first_usable = read_le64(header_copy + 40);
    uint64_t last_usable = read_le64(header_copy + 48);
    if (header_size < 92u || header_size > BLOCKDEV_SECTOR_SIZE ||
        current_lba != header_lba || backup_lba >= disk->sector_count ||
        backup_lba == current_lba || first_usable > last_usable ||
        last_usable >= disk->sector_count ||
        (header_lba == 1u && backup_lba != disk->sector_count - 1u) ||
        (header_lba == disk->sector_count - 1u && backup_lba != 1u))
        return 0;
    for (unsigned i = 16; i < 20; ++i) header_copy[i] = 0;
    if (crc32_bytes(header_copy, header_size) != expected_header_crc) return 0;

    uint64_t entries_lba = read_le64(header_sector + 72);
    uint32_t entry_count = read_le32(header_sector + 80);
    uint32_t entry_size = read_le32(header_sector + 84);
    uint32_t entries_crc = read_le32(header_sector + 88);
    if (!entry_count || entry_count > GPT_MAX_ENTRIES ||
        entry_size != GPT_ENTRY_SIZE) return 0;
    uint64_t bytes = (uint64_t)entry_count * entry_size;
    uint32_t sectors = (uint32_t)((bytes + BLOCKDEV_SECTOR_SIZE - 1u) /
                                  BLOCKDEV_SECTOR_SIZE);
    if (!sectors || entries_lba <= 1u || entries_lba >= disk->sector_count)
        return 0;
    if (header_lba == 1u) {
        if (sectors > disk->sector_count - entries_lba ||
            entries_lba + sectors > first_usable) return 0;
    } else {
        if (entries_lba <= last_usable || entries_lba >= header_lba ||
            sectors > header_lba - entries_lba) return 0;
    }
    if (!blockdev_read(disk, entries_lba, sectors, gpt_entries)) return 0;
    if (crc32_bytes(gpt_entries, (size_t)bytes) != entries_crc) return 0;

    for (uint32_t i = 0; i < entry_count; ++i) {
        const uint8_t *entry = &gpt_entries[(size_t)i * entry_size];
        int empty_guid = 1;
        for (unsigned j = 0; j < 16; ++j) if (entry[j]) empty_guid = 0;
        if (empty_guid) continue;

        uint64_t first = read_le64(entry + 32);
        uint64_t last = read_le64(entry + 40);
        if (first < first_usable || last > last_usable || first > last ||
            last >= disk->sector_count) return 0;
        uint64_t count = last - first + 1u;
        for (size_t j = 0; j < found; ++j) {
            uint64_t other_start = discovered[j].start_lba;
            uint64_t other_count = discovered[j].sector_count;
            if (first < other_start + other_count &&
                other_start < first + count) return 0;
        }
        discovered[found].type = 0xEEu;
        discovered[found].start_lba = first;
        discovered[found].sector_count = count;
        ++found;
    }
    size_t copied = found < capacity ? found : capacity;
    for (size_t i = 0; i < copied; ++i) partitions[i] = discovered[i];
    return copied;
}

size_t partition_scan(block_device_t *disk,
                      mbr_partition_t *partitions, size_t capacity) {
    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    if (!partitions || !capacity) return 0;
    clear_partitions(partitions, capacity, GPT_MAX_ENTRIES);
    if (!disk || !blockdev_read(disk, 0, 1, sector)) return 0;
    if (sector[510] == 0x55u && sector[511] == 0xAAu) {
        int protective = 0;
        for (size_t i = 0; i < MBR_PRIMARY_PARTITIONS; ++i)
            if (sector[446u + i * 16u + 4u] == 0xEEu) protective = 1;
        if (protective) {
            uint8_t header[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
            if (disk->sector_count > 1u &&
                blockdev_read(disk, 1u, 1u, header) && gpt_signature(header)) {
                size_t found = scan_gpt(disk, header, 1u, partitions, capacity);
                if (found) return found;
            }
            /* Recover from a damaged primary header using the backup GPT. */
            uint64_t backup_lba = disk->sector_count - 1u;
            if (backup_lba > 1u &&
                blockdev_read(disk, backup_lba, 1u, header) &&
                gpt_signature(header))
                return scan_gpt(disk, header, backup_lba,
                                partitions, capacity);
            return 0;
        }
    }
    return partition_scan_mbr(disk, partitions, capacity);
}

size_t partition_scan_mbr(block_device_t *disk,
                          mbr_partition_t *partitions, size_t capacity) {
    uint8_t sector[BLOCKDEV_SECTOR_SIZE] __attribute__((aligned(2)));
    mbr_partition_t discovered[MBR_PRIMARY_PARTITIONS];
    size_t found = 0;
    if (!partitions || !capacity) return 0;
    clear_partitions(partitions, capacity, MBR_PRIMARY_PARTITIONS);
    if (!disk || !blockdev_read(disk, 0, 1, sector)) return 0;
    if (sector[510] != 0x55u || sector[511] != 0xAAu) return 0;

    for (size_t i = 0; i < MBR_PRIMARY_PARTITIONS; ++i) {
        const uint8_t *entry = &sector[446u + i * 16u];
        uint8_t type = entry[4];
        uint64_t start = read_le32(entry + 8);
        uint64_t count = read_le32(entry + 12);
        if (!type && !count) continue;
        if (!type || !count || type == 0x05u || type == 0x0Fu || type == 0x85u)
            continue;
        if (start == 0 || start >= disk->sector_count ||
            count > disk->sector_count - start) return 0;
        for (size_t j = 0; j < found; ++j) {
            uint64_t other_start = discovered[j].start_lba;
            uint64_t other_count = discovered[j].sector_count;
            if (start < other_start + other_count &&
                other_start < start + count) return 0;
        }
        discovered[found].type = type;
        discovered[found].start_lba = start;
        discovered[found].sector_count = count;
        ++found;
    }
    size_t copied = found < capacity ? found : capacity;
    for (size_t i = 0; i < copied; ++i) partitions[i] = discovered[i];
    return copied;
}

static int partition_read(block_device_t *device, uint64_t lba,
                          uint32_t count, void *buffer) {
    partition_blockdev_t *view = (partition_blockdev_t *)device->context;
    if (!view || !count || lba >= view->sector_count ||
        count > view->sector_count - lba) return 0;
    return blockdev_read(view->parent, view->start_lba + lba, count, buffer);
}

static int partition_write(block_device_t *device, uint64_t lba,
                           uint32_t count, const void *buffer) {
    partition_blockdev_t *view = (partition_blockdev_t *)device->context;
    if (!view || view->read_only || !count || lba >= view->sector_count ||
        count > view->sector_count - lba) return 0;
    return blockdev_write(view->parent, view->start_lba + lba, count, buffer);
}

static int partition_flush(block_device_t *device) {
    partition_blockdev_t *view = (partition_blockdev_t *)device->context;
    if (!view) return 0;
    return view->read_only ? 1 : blockdev_flush(view->parent);
}

static int partition_view_init_common(partition_blockdev_t *view,
                                      block_device_t *parent,
                                      uint64_t start_lba,
                                      uint64_t sector_count,
                                      int read_only) {
    if (!view || !parent || !sector_count || start_lba == 0 ||
        start_lba >= parent->sector_count ||
        sector_count > parent->sector_count - start_lba ||
        !parent->read ||
        (!read_only && (!parent->write || !parent->flush))) return 0;
    view->parent = parent;
    view->start_lba = start_lba;
    view->sector_count = sector_count;
    view->read_only = read_only;
    view->device.name = read_only ? "partition-read-only" : "partition";
    view->device.sector_count = sector_count;
    view->device.read = partition_read;
    view->device.write = partition_write;
    view->device.flush = partition_flush;
    view->device.context = view;
    return 1;
}

int partition_view_init(partition_blockdev_t *view, block_device_t *parent,
                        uint64_t start_lba, uint64_t sector_count) {
    return partition_view_init_common(view, parent, start_lba,
                                      sector_count, 0);
}

int partition_view_init_read_only(partition_blockdev_t *view,
                                  block_device_t *parent,
                                  uint64_t start_lba, uint64_t sector_count) {
    return partition_view_init_common(view, parent, start_lba,
                                      sector_count, 1);
}
