#include "memory.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

void boot_diag(const char *message) { (void)message; }

static void test_high_memory_allocation(void) {
    struct limine_memmap_entry low = {
        .base = 0x100000ULL, .length = 0x3000ULL, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry high = {
        .base = 0x140000000ULL, .length = 0x4000ULL, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry *entries[] = { &low, &high };
    struct limine_memmap_response map = { .revision = 0, .entry_count = 2, .entries = entries };

    assert(pmm_init(&map, 0xFFFF800000000000ULL));
    assert(pmm_free_count() == 7);
    uint64_t first = pmm_alloc_page();
    uint64_t second = pmm_alloc_page();
    assert(first == 0x100000ULL && second == 0x101000ULL);
    assert(pmm_free_page(first));
    assert(!pmm_free_page(first));
    assert(pmm_free_count() == 6);
    assert(pmm_alloc_page() == 0x100000ULL);
    assert(pmm_alloc_page() == 0x102000ULL);
    assert(pmm_alloc_page() == 0x140000000ULL);
    assert(pmm_alloc_page() == 0x140001000ULL);
    assert(pmm_alloc_page() == 0x140002000ULL);
    assert(pmm_alloc_page() == 0x140003000ULL);
    assert(pmm_alloc_page() == 0);
}

static void test_invalid_free_and_alignment(void) {
    struct limine_memmap_entry usable = {
        .base = 0x200000ULL, .length = 0x2000ULL, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry *entries[] = { &usable };
    struct limine_memmap_response map = { .revision = 0, .entry_count = 1, .entries = entries };
    assert(pmm_init(&map, 0xFFFF800000000000ULL));
    assert(!pmm_free_page(0));
    assert(!pmm_free_page(0x200001ULL));
    assert(!pmm_free_page(0x300000ULL));
    uint64_t page = pmm_alloc_page();
    assert(page == 0x200000ULL);
    assert(pmm_free_page(page));
    assert(pmm_free_count() == 2);
}

static void test_overlapping_and_overflow_ranges(void) {
    struct limine_memmap_entry usable = {
        .base = 0x300000ULL, .length = 0x4000ULL, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry duplicate = {
        .base = 0x301000ULL, .length = 0x2000ULL, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry overflow = {
        .base = PMM_MAX_PHYS_BYTES - 0x1000ULL,
        .length = UINT64_MAX, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry reserved = {
        .base = 0x300000ULL, .length = 0x1000ULL, .type = LIMINE_MEMMAP_RESERVED
    };
    struct limine_memmap_entry *entries[] = { &usable, &duplicate, &overflow, &reserved };
    struct limine_memmap_response map = { .revision = 0, .entry_count = 4, .entries = entries };
    assert(pmm_init(&map, 0xFFFF800000000000ULL));
    assert(pmm_free_count() == 5);
}

static void test_invalid_map(void) {
    assert(!pmm_init(0, 0));
    struct limine_memmap_response empty = { .revision = 0, .entry_count = 0, .entries = 0 };
    assert(!pmm_init(&empty, 0));
}

static void test_bounded_dma_page_allocation(void) {
    struct limine_memmap_entry low = {
        .base = 0x100000ULL, .length = 0x3000ULL,
        .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry high = {
        .base = 0x140000000ULL, .length = 0x4000ULL,
        .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry *entries[] = { &low, &high };
    struct limine_memmap_response map = {
        .revision = 0, .entry_count = 2, .entries = entries
    };
    assert(pmm_init(&map, 0xFFFF800000000000ULL));
    assert(pmm_alloc_page_below(0x100000000ULL) == 0x100000ULL);
    assert(pmm_alloc_page_below(0x100000000ULL) == 0x101000ULL);
    assert(pmm_alloc_page_below(0x100000000ULL) == 0x102000ULL);
    assert(pmm_alloc_page_below(0x100000000ULL) == 0u);
    assert(pmm_alloc_page() == 0x140000000ULL);
}

int main(void) {
    test_high_memory_allocation();
    test_bounded_dma_page_allocation();
    test_invalid_free_and_alignment();
    test_overlapping_and_overflow_ranges();
    test_invalid_map();
    puts("EDITEK PMM TEST: PASS");
    return 0;
}
