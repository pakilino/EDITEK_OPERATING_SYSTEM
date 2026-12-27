#include "memory.h"
#include <stddef.h>

/* Freestanding C runtime primitive used by compiler-generated aggregate clears. */
void *memset(void *destination, int value, size_t count) {
    unsigned char *bytes = (unsigned char *)destination;
    for (size_t i = 0; i < count; ++i) bytes[i] = (unsigned char)value;
    return destination;
}

#define PAGE_SIZE 4096ULL
#define PMM_MAX_PHYS_BYTES (4ULL * 1024ULL * 1024ULL * 1024ULL)
#define PMM_MAX_FRAMES (PMM_MAX_PHYS_BYTES / PAGE_SIZE)
#define PMM_BITMAP_BYTES (PMM_MAX_FRAMES / 8ULL)
#define PMM_FIRST_FRAME (1024ULL * 1024ULL / PAGE_SIZE)

extern void boot_diag(const char *s);

/*
 * A set bit means unavailable. The second bitmap distinguishes frames handed
 * out by this allocator from firmware/kernel-reserved frames, preventing an
 * accidental free of memory that was never allocated here.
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
    if (!memory_map) {
        boot_diag("EDITEK PMM ERROR: NULL MEMORY MAP RESPONSE\r\n");
        return 0;
    }
    boot_diag("EDITEK PMM: RESPONSE POINTER PRESENT\r\n");
    if (!memory_map->entry_count) {
        boot_diag("EDITEK PMM ERROR: EMPTY MEMORY MAP\r\n");
        return 0;
    }
    boot_diag("EDITEK PMM: ENTRY COUNT PRESENT\r\n");
    if (!memory_map->entries) {
        boot_diag("EDITEK PMM ERROR: NULL MEMORY MAP ENTRIES\r\n");
        return 0;
    }
    boot_diag("EDITEK PMM: ENTRY ARRAY PRESENT\r\n");

    boot_diag("EDITEK PMM: BITMAP WRITE TEST\r\n");
    used_bitmap[0] = 0xFF;
    boot_diag("EDITEK PMM: USED BITMAP WRITE OK\r\n");
    allocated_bitmap[0] = 0;
    boot_diag("EDITEK PMM: ALLOCATED BITMAP WRITE OK\r\n");

    for (uint64_t i = 1; i < PMM_BITMAP_BYTES; ++i) {
        used_bitmap[i] = 0xFF;
        allocated_bitmap[i] = 0;
        if ((i & 0x3FFFu) == 0)
            boot_diag("EDITEK PMM: BITMAP PROGRESS\r\n");
    }

    boot_diag("EDITEK PMM: BITMAPS INITIALIZED\r\n");
    free_frames = 0;
    allocation_hint = PMM_FIRST_FRAME;
    direct_map_offset = hhdm_offset;

    boot_diag("EDITEK PMM: SCANNING MEMORY MAP\r\n");
    for (uint64_t i = 0; i < memory_map->entry_count; ++i) {
        const struct limine_memmap_entry *entry = memory_map->entries[i];
        if (!entry || entry->type != LIMINE_MEMMAP_USABLE || !entry->length)
            continue;

        uint64_t end = entry->base + entry->length;
        if (end < entry->base) end = PMM_MAX_PHYS_BYTES;
        if (entry->base >= PMM_MAX_PHYS_BYTES) continue;
        if (end > PMM_MAX_PHYS_BYTES) end = PMM_MAX_PHYS_BYTES;

        uint64_t first = (entry->base + PAGE_SIZE - 1) / PAGE_SIZE;
        uint64_t last = end / PAGE_SIZE;
        if (first < PMM_FIRST_FRAME) first = PMM_FIRST_FRAME;
        if (last > PMM_MAX_FRAMES) last = PMM_MAX_FRAMES;

        for (uint64_t frame = first; frame < last; ++frame) {
            if (bit_test(used_bitmap, frame)) {
                bit_clear(used_bitmap, frame);
                ++free_frames;
            }
        }
    }

    boot_diag("EDITEK PMM: MEMORY MAP SCAN COMPLETE\r\n");
    if (!free_frames) {
        boot_diag("EDITEK PMM ERROR: NO USABLE FRAMES\r\n");
        return 0;
    }

    boot_diag("EDITEK PMM: PHYSICAL FRAME ALLOCATOR READY\r\n");
    return 1;
}

uint64_t pmm_alloc_page(void) {
    if (!free_frames) return 0;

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
    if (frame < allocation_hint) allocation_hint = frame;
    return 1;
}

uint64_t pmm_free_count(void) {
    return free_frames;
}

void *pmm_phys_to_virt(uint64_t physical_address) {
    if (!direct_map_offset || physical_address > UINT64_MAX - direct_map_offset)
        return 0;
    return (void *)(uintptr_t)(direct_map_offset + physical_address);
}
