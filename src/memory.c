#include "memory.h"
#include <stddef.h>

void *memset(void *destination, int value, size_t count) {
    unsigned char *bytes = (unsigned char *)destination;
    for (size_t i = 0; i < count; ++i) bytes[i] = (unsigned char)value;
    return destination;
}

#define PAGE_SIZE PMM_PAGE_SIZE
#define PMM_MAX_FRAMES (PMM_MAX_PHYS_BYTES / PAGE_SIZE)
#define PMM_BITMAP_BYTES (PMM_MAX_FRAMES / 8ULL)
#define PMM_FIRST_FRAME (1024ULL * 1024ULL / PAGE_SIZE)

extern void boot_diag(const char *s);

/*
 * A set bit means unavailable. The second bitmap distinguishes frames handed
 * out by this allocator from firmware/kernel-reserved frames.
 * A 64 GiB address window requires 4 MiB total bitmap storage.
 */
static uint8_t used_bitmap[PMM_BITMAP_BYTES];
static uint8_t allocated_bitmap[PMM_BITMAP_BYTES];
static uint64_t free_frames;
static uint64_t allocation_hint = PMM_FIRST_FRAME;
static uint64_t direct_map_offset;

static int bit_test(const uint8_t *map, uint64_t bit) {
    return (map[bit >> 3] & (uint8_t)(1u << (bit & 7u))) != 0;
}
static void bit_set(uint8_t *map, uint64_t bit) {
    map[bit >> 3] |= (uint8_t)(1u << (bit & 7u));
}
static void bit_clear(uint8_t *map, uint64_t bit) {
    map[bit >> 3] &= (uint8_t)~(1u << (bit & 7u));
}

int pmm_init(const struct limine_memmap_response *memory_map, uint64_t hhdm_offset) {
    boot_diag("EDITEK PMM: INIT ENTERED\r\n");
    if (!memory_map || !memory_map->entry_count || !memory_map->entries) {
        boot_diag("EDITEK PMM ERROR: INVALID MEMORY MAP\r\n");
        return 0;
    }

    for (uint64_t i = 0; i < PMM_BITMAP_BYTES; ++i) {
        used_bitmap[i] = 0xFF;
        allocated_bitmap[i] = 0;
    }
    free_frames = 0;
    allocation_hint = PMM_FIRST_FRAME;
    direct_map_offset = hhdm_offset;

    for (uint64_t i = 0; i < memory_map->entry_count; ++i) {
        const struct limine_memmap_entry *entry = memory_map->entries[i];
        if (!entry || entry->type != LIMINE_MEMMAP_USABLE || !entry->length)
            continue;
        if (entry->base >= PMM_MAX_PHYS_BYTES)
            continue;

        uint64_t end = entry->base + entry->length;
        if (end < entry->base || end > PMM_MAX_PHYS_BYTES)
            end = PMM_MAX_PHYS_BYTES;

        /* Round up without an addition that could overflow. */
        uint64_t first = entry->base / PAGE_SIZE;
        if (entry->base % PAGE_SIZE)
            ++first;
        uint64_t last = end / PAGE_SIZE;
        if (first < PMM_FIRST_FRAME)
            first = PMM_FIRST_FRAME;
        if (last > PMM_MAX_FRAMES)
            last = PMM_MAX_FRAMES;

        for (uint64_t frame = first; frame < last; ++frame) {
            if (bit_test(used_bitmap, frame)) {
                bit_clear(used_bitmap, frame);
                ++free_frames;
            }
        }
    }

    if (!free_frames) {
        boot_diag("EDITEK PMM ERROR: NO USABLE FRAMES\r\n");
        return 0;
    }
    boot_diag("EDITEK PMM: 64 GIB PHYSICAL FRAME ALLOCATOR READY\r\n");
    return 1;
}

uint64_t pmm_alloc_page(void) {
    if (!free_frames)
        return 0;
    for (uint64_t frame = allocation_hint; frame < PMM_MAX_FRAMES; ++frame) {
        if (!bit_test(used_bitmap, frame)) {
            bit_set(used_bitmap, frame);
            bit_set(allocated_bitmap, frame);
            --free_frames;
            allocation_hint = frame + 1;
            return frame * PAGE_SIZE;
        }
    }
    for (uint64_t frame = PMM_FIRST_FRAME; frame < allocation_hint; ++frame) {
        if (!bit_test(used_bitmap, frame)) {
            bit_set(used_bitmap, frame);
            bit_set(allocated_bitmap, frame);
            --free_frames;
            allocation_hint = frame + 1;
            return frame * PAGE_SIZE;
        }
    }
    return 0;
}

int pmm_free_page(uint64_t physical_address) {
    if (!physical_address || (physical_address & (PAGE_SIZE - 1)))
        return 0;
    uint64_t frame = physical_address / PAGE_SIZE;
    if (frame < PMM_FIRST_FRAME || frame >= PMM_MAX_FRAMES ||
        !bit_test(allocated_bitmap, frame))
        return 0;
    bit_clear(allocated_bitmap, frame);
    bit_clear(used_bitmap, frame);
    ++free_frames;
    if (frame < allocation_hint)
        allocation_hint = frame;
    return 1;
}

uint64_t pmm_free_count(void) {
    return free_frames;
}

void *pmm_phys_to_virt(uint64_t physical_address) {
    if (!direct_map_offset || physical_address >= PMM_MAX_PHYS_BYTES ||
        physical_address > UINT64_MAX - direct_map_offset)
        return 0;
    return (void *)(uintptr_t)(direct_map_offset + physical_address);
}


/* Find and reserve a contiguous run without crossing unavailable frames.
   max_address is exclusive, matching the DMA address-width limit contract. */
static uint64_t pmm_find_contiguous_run(uint64_t first, uint64_t end,
                                        uint64_t page_count) {
    if (first < PMM_FIRST_FRAME) first = PMM_FIRST_FRAME;
    if (end > PMM_MAX_FRAMES) end = PMM_MAX_FRAMES;
    if (first >= end || page_count > end - first) return 0;

    uint64_t run = 0;
    uint64_t run_start = 0;
    for (uint64_t frame = first; frame < end; ++frame) {
        if (!bit_test(used_bitmap, frame)) {
            if (!run) run_start = frame;
            ++run;
            if (run == page_count) {
                for (uint64_t reserved = run_start;
                     reserved < run_start + page_count; ++reserved) {
                    bit_set(used_bitmap, reserved);
                    bit_set(allocated_bitmap, reserved);
                }
                free_frames -= page_count;
                allocation_hint = run_start + page_count;
                if (allocation_hint >= PMM_MAX_FRAMES)
                    allocation_hint = PMM_FIRST_FRAME;
                return run_start * PAGE_SIZE;
            }
        } else {
            run = 0;
        }
    }
    return 0;
}

uint64_t pmm_alloc_contiguous_pages(size_t page_count, uint64_t max_address) {
    if (!page_count || !free_frames || max_address <= PAGE_SIZE ||
        max_address > PMM_MAX_PHYS_BYTES) return 0;
    uint64_t limit_frame = max_address / PAGE_SIZE;
    if (limit_frame <= PMM_FIRST_FRAME ||
        (uint64_t)page_count > limit_frame - PMM_FIRST_FRAME) return 0;

    uint64_t hint = allocation_hint;
    if (hint < PMM_FIRST_FRAME || hint >= limit_frame)
        hint = PMM_FIRST_FRAME;
    uint64_t result = pmm_find_contiguous_run(hint, limit_frame,
                                              (uint64_t)page_count);
    if (!result && hint > PMM_FIRST_FRAME)
        result = pmm_find_contiguous_run(PMM_FIRST_FRAME, hint,
                                         (uint64_t)page_count);
    return result;
}

int pmm_free_contiguous_pages(uint64_t physical_address, size_t page_count) {
    if (!physical_address || (physical_address & (PAGE_SIZE - 1u)) ||
        !page_count || physical_address >= PMM_MAX_PHYS_BYTES) return 0;
    uint64_t first = physical_address / PAGE_SIZE;
    if (first < PMM_FIRST_FRAME || (uint64_t)page_count > PMM_MAX_FRAMES - first)
        return 0;

    /* Validate the entire run before changing allocator state. */
    for (uint64_t frame = first; frame < first + (uint64_t)page_count; ++frame)
        if (!bit_test(allocated_bitmap, frame)) return 0;

    for (uint64_t frame = first; frame < first + (uint64_t)page_count; ++frame) {
        bit_clear(allocated_bitmap, frame);
        bit_clear(used_bitmap, frame);
    }
    free_frames += (uint64_t)page_count;
    if (first < allocation_hint) allocation_hint = first;
    return 1;
}
