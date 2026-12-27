#include "pmm.h"

/*
 * Experimental bootstrap physical-page allocator.
 * Only Limine USABLE ranges are admitted. This module is compiled into the
 * kernel for validation, but pmm_init() is deliberately not called at boot.
 * It is single-core and must not be used concurrently.
 */
#define PMM_MAX_PAGES (PMM_MAX_PHYSICAL_BYTES / PMM_PAGE_SIZE)
#define PMM_BITMAP_BYTES (PMM_MAX_PAGES / 8ULL)
#define PMM_FIRST_ALLOCATABLE_PAGE 256ULL

static uint8_t allocated[PMM_BITMAP_BYTES];
static uint8_t usable[PMM_BITMAP_BYTES];
static uint64_t page_limit;
static uint64_t next_hint;
static uint64_t free_pages;
static uint64_t usable_pages;
static int initialized;

static void bit_set(uint8_t *map, uint64_t page) {
    map[page >> 3] |= (uint8_t)(1u << (page & 7u));
}
static void bit_clear(uint8_t *map, uint64_t page) {
    map[page >> 3] &= (uint8_t)~(1u << (page & 7u));
}
static int bit_test(const uint8_t *map, uint64_t page) {
    return (map[page >> 3] & (uint8_t)(1u << (page & 7u))) != 0;
}

int pmm_init(const struct limine_memmap_response *memory_map) {
    if (!memory_map || !memory_map->entries || !memory_map->entry_count)
        return 0;

    for (uint64_t i = 0; i < PMM_BITMAP_BYTES; ++i) {
        allocated[i] = 0xFFu;
        usable[i] = 0;
    }
    page_limit = PMM_MAX_PAGES;
    next_hint = PMM_FIRST_ALLOCATABLE_PAGE;
    free_pages = 0;
    usable_pages = 0;
    initialized = 0;

    for (uint64_t i = 0; i < memory_map->entry_count; ++i) {
        const struct limine_memmap_entry *entry = memory_map->entries[i];
        if (!entry || entry->type != LIMINE_MEMMAP_USABLE ||
            entry->length == 0 || entry->base >= PMM_MAX_PHYSICAL_BYTES ||
            entry->base > UINT64_MAX - (PMM_PAGE_SIZE - 1))
            continue;

        uint64_t start = (entry->base + PMM_PAGE_SIZE - 1) &
                         ~(PMM_PAGE_SIZE - 1);
        uint64_t end = entry->base + entry->length;
        if (end < entry->base || end > PMM_MAX_PHYSICAL_BYTES)
            end = PMM_MAX_PHYSICAL_BYTES;
        end &= ~(PMM_PAGE_SIZE - 1);
        if (start >= end) continue;

        for (uint64_t address = start; address < end;
             address += PMM_PAGE_SIZE) {
            uint64_t page = address / PMM_PAGE_SIZE;
            if (!bit_test(usable, page)) {
                bit_set(usable, page);
                bit_clear(allocated, page);
                ++usable_pages;
                ++free_pages;
            }
        }
    }

    /* Never allocate the first MiB, even if firmware marks it usable. */
    for (uint64_t page = 0; page < PMM_FIRST_ALLOCATABLE_PAGE; ++page) {
        if (bit_test(usable, page) && !bit_test(allocated, page)) {
            bit_set(allocated, page);
            --free_pages;
        }
    }

    initialized = usable_pages > 0;
    return initialized;
}

uint64_t pmm_alloc_page(void) {
    if (!initialized || free_pages == 0) return 0;

    /* First-fit from a rotating hint; wrap once to avoid rescanning low pages. */
    for (uint64_t pass = 0; pass < 2; ++pass) {
        uint64_t begin = pass == 0 ? next_hint : PMM_FIRST_ALLOCATABLE_PAGE;
        uint64_t end = pass == 0 ? page_limit : next_hint;
        for (uint64_t page = begin; page < end; ++page) {
            if (bit_test(usable, page) && !bit_test(allocated, page)) {
                bit_set(allocated, page);
                --free_pages;
                next_hint = page + 1;
                if (next_hint >= page_limit)
                    next_hint = PMM_FIRST_ALLOCATABLE_PAGE;
                return page * PMM_PAGE_SIZE;
            }
        }
    }
    return 0;
}

int pmm_free_page(uint64_t physical_address) {
    if (!initialized || (physical_address & (PMM_PAGE_SIZE - 1)) != 0)
        return 0;
    uint64_t page = physical_address / PMM_PAGE_SIZE;
    if (page < PMM_FIRST_ALLOCATABLE_PAGE || page >= page_limit ||
        !bit_test(usable, page) || !bit_test(allocated, page))
        return 0;
    bit_clear(allocated, page);
    ++free_pages;
    if (page < next_hint) next_hint = page;
    return 1;
}

uint64_t pmm_total_free_pages(void) {
    return initialized ? free_pages : 0;
}
uint64_t pmm_total_usable_pages(void) {
    return initialized ? usable_pages : 0;
}
