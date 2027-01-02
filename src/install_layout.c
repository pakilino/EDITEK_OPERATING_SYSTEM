#include "install_layout.h"
#include <stddef.h>

const uint8_t editek_install_esp_type_guid[16] = {
    0x28u, 0x73u, 0x2Au, 0xC1u, 0x1Fu, 0xF8u, 0xD2u, 0x11u,
    0xBAu, 0x4Bu, 0x00u, 0xA0u, 0xC9u, 0x3Eu, 0xC9u, 0x3Bu
};

/* 7d454449-5445-4b4f-5345-445954454b01, encoded as GPT GUID bytes. */
const uint8_t editek_install_system_type_guid[16] = {
    0x49u, 0x44u, 0x45u, 0x7Du, 0x45u, 0x54u, 0x4Fu, 0x4Bu,
    0x53u, 0x45u, 0x44u, 0x59u, 0x54u, 0x45u, 0x4Bu, 0x01u
};

static int align_up(uint64_t value, uint64_t alignment, uint64_t *result) {
    uint64_t remainder;
    uint64_t add;
    if (!alignment || !result) return 0;
    remainder = value % alignment;
    add = remainder ? alignment - remainder : 0u;
    if (value > UINT64_MAX - add) return 0;
    *result = value + add;
    return 1;
}

int editek_install_layout_plan(uint64_t disk_sector_count,
                               editek_install_layout_t *layout) {
    editek_install_layout_t plan;
    uint64_t system_start;
    uint64_t last_usable;

    if (!layout || disk_sector_count < 2u) return 0;

    /* GPT reserves LBAs 0..33 at the front and 33 sectors at the end:
       128 entries * 128 bytes = 32 sectors, plus the backup header. */
    if (disk_sector_count <= 34u) return 0;
    last_usable = disk_sector_count - 34u;
    if (!align_up(EDITEK_INSTALL_ALIGNMENT_SECTORS +
                  EDITEK_INSTALL_ESP_SECTORS,
                  EDITEK_INSTALL_ALIGNMENT_SECTORS, &system_start))
        return 0;
    if (last_usable < system_start ||
        last_usable - system_start + 1u <
            EDITEK_INSTALL_MIN_SYSTEM_SECTORS)
        return 0;

    plan.disk_sector_count = disk_sector_count;
    plan.first_usable_lba = 34u;
    plan.last_usable_lba = last_usable;
    plan.esp_start_lba = EDITEK_INSTALL_ALIGNMENT_SECTORS;
    plan.esp_sector_count = EDITEK_INSTALL_ESP_SECTORS;
    plan.system_start_lba = system_start;
    plan.system_sector_count = last_usable - system_start + 1u;

    /* Keep the caller's output untouched on every failure path. */
    *layout = plan;
    return 1;
}


static int extent_end(uint64_t start, uint64_t count, uint64_t *end) {
    if (!count || !end || start > UINT64_MAX - (count - 1u)) return 0;
    *end = start + count - 1u;
    return 1;
}

static int occupied_extents_valid(uint64_t first_usable_lba,
                                   uint64_t last_usable_lba,
                                   const editek_partition_extent_t *occupied,
                                   size_t occupied_count) {
    if (first_usable_lba > last_usable_lba ||
        (occupied_count && !occupied))
        return 0;
    for (size_t i = 0; i < occupied_count; ++i) {
        uint64_t end_i;
        if (!extent_end(occupied[i].start_lba, occupied[i].sector_count, &end_i) ||
            occupied[i].start_lba < first_usable_lba || end_i > last_usable_lba)
            return 0;
        for (size_t j = i + 1u; j < occupied_count; ++j) {
            uint64_t end_j;
            if (!extent_end(occupied[j].start_lba, occupied[j].sector_count, &end_j) ||
                occupied[j].start_lba < first_usable_lba || end_j > last_usable_lba)
                return 0;
            if (occupied[i].start_lba <= end_j && occupied[j].start_lba <= end_i)
                return 0;
        }
    }
    return 1;
}

int editek_partition_extent_valid(uint64_t first_usable_lba,
                                  uint64_t last_usable_lba,
                                  const editek_partition_extent_t *occupied,
                                  size_t occupied_count,
                                  uint64_t start_lba,
                                  uint64_t sector_count) {
    uint64_t end;
    if (!occupied_extents_valid(first_usable_lba, last_usable_lba,
                                occupied, occupied_count) ||
        !extent_end(start_lba, sector_count, &end) ||
        start_lba < first_usable_lba || end > last_usable_lba)
        return 0;
    for (size_t i = 0; i < occupied_count; ++i) {
        uint64_t other_end;
        if (!extent_end(occupied[i].start_lba,
                        occupied[i].sector_count, &other_end) ||
            occupied[i].start_lba < first_usable_lba ||
            other_end > last_usable_lba)
            return 0;
        if (start_lba <= other_end && occupied[i].start_lba <= end)
            return 0;
    }
    return 1;
}

int editek_partition_find_free_extent(uint64_t first_usable_lba,
                                      uint64_t last_usable_lba,
                                      const editek_partition_extent_t *occupied,
                                      size_t occupied_count,
                                      uint64_t minimum_sectors,
                                      uint64_t alignment_sectors,
                                      editek_partition_extent_t *result) {
    uint64_t cursor;
    if (!result || !minimum_sectors || !alignment_sectors ||
        !occupied_extents_valid(first_usable_lba, last_usable_lba,
                                 occupied, occupied_count))
        return 0;
    /* Reject malformed or mutually overlapping occupied entries before
       planning. A corrupt table must never be treated as free space. */
    for (size_t i = 0; i < occupied_count; ++i) {
        uint64_t end_i;
        if (!extent_end(occupied[i].start_lba, occupied[i].sector_count, &end_i) ||
            occupied[i].start_lba < first_usable_lba || end_i > last_usable_lba)
            return 0;
        for (size_t j = i + 1u; j < occupied_count; ++j) {
            uint64_t end_j;
            if (!extent_end(occupied[j].start_lba, occupied[j].sector_count, &end_j) ||
                occupied[j].start_lba < first_usable_lba || end_j > last_usable_lba ||
                (occupied[i].start_lba <= end_j && occupied[j].start_lba <= end_i))
                return 0;
        }
    }
    cursor = first_usable_lba;
    /* Repeatedly select the next partition by start LBA; this avoids sorting
       caller data or allocating memory in the freestanding kernel. */
    for (size_t pass = 0; pass <= occupied_count; ++pass) {
        uint64_t next_start = UINT64_MAX, next_end = 0;
        int found = 0;
        for (size_t i = 0; i < occupied_count; ++i) {
            uint64_t end;
            if (!extent_end(occupied[i].start_lba,
                            occupied[i].sector_count, &end) ||
                occupied[i].start_lba < first_usable_lba ||
                end > last_usable_lba)
                return 0;
            if (occupied[i].start_lba >= cursor &&
                (!found || occupied[i].start_lba < next_start)) {
                next_start = occupied[i].start_lba;
                next_end = end;
                found = 1;
            }
        }
        uint64_t remainder = cursor % alignment_sectors;
        uint64_t aligned = cursor;
        if (remainder) {
            uint64_t add = alignment_sectors - remainder;
            if (cursor > UINT64_MAX - add) return 0;
            aligned += add;
        }
        if (found && next_start > aligned &&
            next_start - aligned >= minimum_sectors) {
            uint64_t count = next_start - aligned;
            count -= count % alignment_sectors;
            if (count >= minimum_sectors) {
                editek_partition_extent_t candidate = {aligned, count};
                *result = candidate;
                return 1;
            }
        }
        if (!found) {
            if (aligned <= last_usable_lba &&
                last_usable_lba - aligned + 1u >= minimum_sectors) {
                uint64_t count = last_usable_lba - aligned + 1u;
                count -= count % alignment_sectors;
                if (count >= minimum_sectors) {
                    editek_partition_extent_t candidate = {aligned, count};
                    *result = candidate;
                    return 1;
                }
            }
            return 0;
        }
        if (next_end == UINT64_MAX) return 0;
        cursor = next_end + 1u;
    }
    return 0;
}
