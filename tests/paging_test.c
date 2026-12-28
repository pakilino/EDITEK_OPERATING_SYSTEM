#include "paging.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define N 16

typedef struct {
    uint64_t physical[N];
    uint64_t tables[N][512];
    int used[N];
    unsigned invalidations;
} memory_t;

static uint64_t allocate_page(void *context) {
    memory_t *memory = context;
    for (int i = 0; i < N; ++i) {
        if (!memory->used[i]) {
            memory->used[i] = 1;
            memset(memory->tables[i], 0, VMM_PAGE_SIZE);
            return memory->physical[i];
        }
    }
    return 0;
}

static void free_page(void *context, uint64_t physical) {
    memory_t *memory = context;
    for (int i = 0; i < N; ++i)
        if (memory->physical[i] == physical)
            memory->used[i] = 0;
}

static void *physical_to_virtual(void *context, uint64_t physical) {
    memory_t *memory = context;
    for (int i = 0; i < N; ++i)
        if (memory->physical[i] == physical)
            return memory->tables[i];
    return 0;
}

static void invalidate(void *context, uint64_t address) {
    (void)address;
    ((memory_t *)context)->invalidations++;
}

static unsigned used_pages(const memory_t *memory) {
    unsigned count = 0;
    for (int i = 0; i < N; ++i)
        if (memory->used[i]) ++count;
    return count;
}

static void init_memory(memory_t *memory) {
    memset(memory, 0, sizeof(*memory));
    for (int i = 0; i < N; ++i)
        memory->physical[i] = 0x100000 + (uint64_t)i * VMM_PAGE_SIZE;
    memory->used[0] = 1;
}

static void test_lower_half_tables_are_reclaimed(void) {
    memory_t memory;
    init_memory(&memory);
    vmm_space_t space;
    assert(vmm_space_init(&space, memory.physical[0], &memory,
                          allocate_page, free_page,
                          physical_to_virtual, invalidate));
    assert(vmm_map_page(&space, 0x400000, 0x23456000,
                        VMM_PAGE_USER | VMM_PAGE_WRITABLE));
    assert(vmm_map_page(&space, 0x401000, 0x23457000,
                        VMM_PAGE_USER | VMM_PAGE_WRITABLE));
    assert(used_pages(&memory) == 4);
    assert(vmm_unmap_page(&space, 0x400000));
    assert(used_pages(&memory) == 4); /* sibling mapping keeps the tables */
    assert(vmm_translate(&space, 0x401000, 0, 0));
    assert(vmm_unmap_page(&space, 0x401000));
    assert(used_pages(&memory) == 1); /* last leaf releases all three tables */
    assert(!vmm_translate(&space, 0x400000, 0, 0));
    assert(!vmm_translate(&space, 0x401000, 0, 0));
}

static void test_allocation_failure_rolls_back(void) {
    memory_t memory;
    init_memory(&memory);
    /* Root plus only two free frames: a 4-level map needs three tables. */
    for (int i = 3; i < N; ++i)
        memory.used[i] = 1;

    vmm_space_t space;
    assert(vmm_space_init(&space, memory.physical[0], &memory,
                          allocate_page, free_page,
                          physical_to_virtual, invalidate));
    unsigned baseline_pages = used_pages(&memory);
    assert(!vmm_map_page(&space, 0xffff900012345000ULL, 0x23456000ULL, 0));
    assert(used_pages(&memory) == baseline_pages);
    assert(!memory.invalidations);
}

int main(void) {
    memory_t memory;
    init_memory(&memory);

    vmm_space_t space;
    assert(vmm_space_init(&space, memory.physical[0], &memory,
                          allocate_page, free_page,
                          physical_to_virtual, invalidate));

    const uint64_t virtual_address = 0xffff900012345000ULL;
    const uint64_t physical_address = 0x23456000ULL;
    uint64_t translated = 0;
    uint64_t flags = 0;

    vmm_set_nx_enabled(0);
    assert(vmm_map_page(&space, virtual_address, physical_address,
                        VMM_PAGE_WRITABLE));
    assert(used_pages(&memory) == 4);
    assert(vmm_translate(&space, virtual_address + 0x123,
                         &translated, &flags));
    assert(translated == physical_address + 0x123);
    assert(flags & VMM_PAGE_WRITABLE);
    assert(!(flags & VMM_PAGE_USER));

    /* A duplicate mapping must fail without consuming more page tables. */
    assert(!vmm_map_page(&space, virtual_address, physical_address,
                         VMM_PAGE_WRITABLE));
    assert(used_pages(&memory) == 4);

    assert(!vmm_map_page(&space, virtual_address + VMM_PAGE_SIZE,
                         physical_address, VMM_PAGE_NO_EXEC));
    assert(!vmm_map_page(&space, virtual_address, physical_address, 0));
    assert(!vmm_map_page(&space, 0x0000800000000000ULL,
                         physical_address, 0));
    assert(!vmm_map_page(&space, virtual_address + 1,
                         physical_address, 0));

    assert(vmm_unmap_page(&space, virtual_address));
    assert(used_pages(&memory) == 4); /* shared upper-half tables stay intact */
    assert(!vmm_translate(&space, virtual_address, &translated, &flags));

    vmm_set_nx_enabled(1);
    assert(vmm_map_page(&space, virtual_address, physical_address,
                        VMM_PAGE_NO_EXEC | VMM_PAGE_USER));
    assert(vmm_translate(&space, virtual_address, &translated, &flags));
    assert((flags & VMM_PAGE_NO_EXEC) && (flags & VMM_PAGE_USER));
    assert(vmm_unmap_page(&space, virtual_address));
    assert(!vmm_translate(&space, virtual_address, &translated, &flags));

    assert(vmm_map_page(&space, virtual_address, physical_address,
                        VMM_PAGE_WRITABLE | VMM_PAGE_WRITE_THROUGH |
                        VMM_PAGE_CACHE_DISABLE));
    assert(vmm_translate(&space, virtual_address, &translated, &flags));
    assert((flags & VMM_PAGE_WRITE_THROUGH) &&
           (flags & VMM_PAGE_CACHE_DISABLE));
    assert(vmm_unmap_page(&space, virtual_address));
    assert(!vmm_unmap_page(&space, virtual_address));
    assert(memory.invalidations == 6);

    test_allocation_failure_rolls_back();
    test_lower_half_tables_are_reclaimed();
    puts("EDITEK VMM TEST: PASS");
    return 0;
}
