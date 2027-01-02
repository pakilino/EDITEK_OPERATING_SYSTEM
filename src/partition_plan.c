#include "partition_plan.h"

#include <stdint.h>

static int add_overflows_u64(uint64_t a, uint64_t b) {
    return b > UINT64_MAX - a;
}

static int ranges_overlap(uint64_t a_start, uint64_t a_count,
                          uint64_t b_start, uint64_t b_count) {
    if (!a_count || !b_count || add_overflows_u64(a_start, a_count) ||
        add_overflows_u64(b_start, b_count))
        return 1;
    return a_start < b_start + b_count && b_start < a_start + a_count;
}

static int validate_existing(uint64_t first_usable_lba,
                             uint64_t last_usable_lba,
                             const mbr_partition_t *existing,
                             size_t existing_count) {
    if (existing_count > PARTITION_MAX_ENTRIES ||
        (existing_count && !existing) ||
        first_usable_lba > last_usable_lba)
        return 0;
    for (size_t i = 0; i < existing_count; ++i) {
        if (!existing[i].sector_count ||
            existing[i].start_lba < first_usable_lba ||
            add_overflows_u64(existing[i].start_lba,
                              existing[i].sector_count) ||
            existing[i].start_lba + existing[i].sector_count - 1u >
                last_usable_lba)
            return 0;
        for (size_t j = 0; j < i; ++j)
            if (ranges_overlap(existing[i].start_lba,
                               existing[i].sector_count,
                               existing[j].start_lba,
                               existing[j].sector_count))
                return 0;
    }
    return 1;
}

static int align_up_u64(uint64_t value, uint64_t alignment,
                        uint64_t *result) {
    uint64_t remainder, add;
    if (!alignment || !result) return 0;
    remainder = value % alignment;
    add = remainder ? alignment - remainder : 0u;
    if (add_overflows_u64(value, add)) return 0;
    *result = value + add;
    return 1;
}

int edi_partition_extent_is_available(uint64_t first_usable_lba,
                                      uint64_t last_usable_lba,
                                      const mbr_partition_t *existing,
                                      size_t existing_count,
                                      uint64_t start_lba,
                                      uint64_t sector_count) {
    if (!validate_existing(first_usable_lba, last_usable_lba,
                            existing, existing_count) || !sector_count ||
        start_lba < first_usable_lba ||
        add_overflows_u64(start_lba, sector_count - 1u) ||
        start_lba + sector_count - 1u > last_usable_lba)
        return 0;

    for (size_t i = 0; i < existing_count; ++i) {
        if (!existing[i].sector_count ||
            add_overflows_u64(existing[i].start_lba,
                              existing[i].sector_count))
            return 0;
        if (ranges_overlap(start_lba, sector_count,
                           existing[i].start_lba,
                           existing[i].sector_count))
            return 0;
    }
    return 1;
}

int edi_partition_find_free_extent(uint64_t first_usable_lba,
                                   uint64_t last_usable_lba,
                                   const mbr_partition_t *existing,
                                   size_t existing_count,
                                   uint64_t minimum_sectors,
                                   uint64_t alignment_sectors,
                                   edi_partition_extent_t *extent) {
    uint64_t candidate;
    if (!extent || !minimum_sectors ||
        !validate_existing(first_usable_lba, last_usable_lba,
                            existing, existing_count) ||
        !align_up_u64(first_usable_lba, alignment_sectors, &candidate))
        return 0;

    /* Repeatedly advance past every extent intersecting the candidate range.
       The loop is bounded by the maximum supported GPT entry count. */
    for (size_t pass = 0; pass <= PARTITION_MAX_ENTRIES; ++pass) {
        uint64_t candidate_last;
        int moved = 0;
        if (add_overflows_u64(candidate, minimum_sectors - 1u))
            return 0;
        candidate_last = candidate + minimum_sectors - 1u;
        if (candidate_last > last_usable_lba) return 0;

        for (size_t i = 0; i < existing_count; ++i) {
            uint64_t next;
            if (!existing[i].sector_count ||
                add_overflows_u64(existing[i].start_lba,
                                  existing[i].sector_count))
                return 0;
            if (!ranges_overlap(candidate, minimum_sectors,
                                existing[i].start_lba,
                                existing[i].sector_count))
                continue;
            if (!align_up_u64(existing[i].start_lba +
                              existing[i].sector_count,
                              alignment_sectors, &next))
                return 0;
            if (next <= candidate) return 0;
            candidate = next;
            moved = 1;
            break;
        }
        if (!moved) {
            extent->start_lba = candidate;
            extent->sector_count = minimum_sectors;
            return 1;
        }
    }
    return 0;
}
