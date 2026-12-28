#include "paging.h"

#define ADDRESS_MASK 0x000ffffffffff000ULL
#define ENTRY_HUGE (1ULL << 7)
#define ENTRY_REQUIRED (VMM_PAGE_WRITABLE | VMM_PAGE_USER)
#define ALLOWED_FLAGS (VMM_PAGE_WRITABLE | VMM_PAGE_USER | \
                       VMM_PAGE_WRITE_THROUGH | VMM_PAGE_CACHE_DISABLE | \
                       VMM_PAGE_NO_EXEC)

static int nx_active;

typedef struct {
    uint64_t *table;
    unsigned index;
    uint64_t original;
    uint64_t allocated_physical;
} map_change_t;

void vmm_set_nx_enabled(int enabled) { nx_active = enabled != 0; }
int vmm_nx_enabled(void) { return nx_active; }

static int is_canonical(uint64_t address) {
    uint64_t upper = address >> 48;
    return (address & (1ULL << 47)) ? upper == 0xffff : upper == 0;
}

static uint64_t *table_from_physical(vmm_space_t *space, uint64_t physical) {
    if (!space || !space->phys_to_virt ||
        (physical & (VMM_PAGE_SIZE - 1)) || (physical & ~ADDRESS_MASK))
        return 0;
    return (uint64_t *)space->phys_to_virt(space->context, physical);
}

static void rollback_map(vmm_space_t *space, map_change_t changes[3],
                         unsigned change_count) {
    while (change_count) {
        map_change_t *change = &changes[--change_count];
        change->table[change->index] = change->original;
        if (change->allocated_physical)
            space->free_page(space->context, change->allocated_physical);
    }
}

static int table_is_empty(const uint64_t *table) {
    if (!table) return 0;
    for (unsigned i = 0; i < 512; ++i)
        if (table[i] & VMM_PAGE_PRESENT) return 0;
    return 1;
}

int vmm_space_init(vmm_space_t *space, uint64_t root_physical,
                   void *context, vmm_alloc_page_fn alloc_page,
                   vmm_free_page_fn free_page,
                   vmm_phys_to_virt_fn phys_to_virt,
                   vmm_invalidate_fn invalidate) {
    if (!space || !root_physical ||
        (root_physical & (VMM_PAGE_SIZE - 1)) ||
        (root_physical & ~ADDRESS_MASK) ||
        !alloc_page || !free_page || !phys_to_virt ||
        !phys_to_virt(context, root_physical))
        return 0;
    space->root_physical = root_physical;
    space->context = context;
    space->alloc_page = alloc_page;
    space->free_page = free_page;
    space->phys_to_virt = phys_to_virt;
    space->invalidate = invalidate;
    return 1;
}

int vmm_map_page(vmm_space_t *space, uint64_t virtual_address,
                 uint64_t physical_address, uint64_t flags) {
    if (!space || !is_canonical(virtual_address) ||
        (virtual_address & (VMM_PAGE_SIZE - 1)) ||
        (physical_address & (VMM_PAGE_SIZE - 1)) ||
        (physical_address & ~ADDRESS_MASK) ||
        (flags & ~ALLOWED_FLAGS) ||
        ((flags & VMM_PAGE_NO_EXEC) && !nx_active))
        return 0;

    uint64_t *table = table_from_physical(space, space->root_physical);
    if (!table) return 0;
    const unsigned indices[3] = {
        (unsigned)((virtual_address >> 39) & 0x1ff),
        (unsigned)((virtual_address >> 30) & 0x1ff),
        (unsigned)((virtual_address >> 21) & 0x1ff)
    };
    const uint64_t required = flags & ENTRY_REQUIRED;
    map_change_t changes[3] = {{0}};
    unsigned change_count = 0;

    for (unsigned level = 0; level < 3; ++level) {
        unsigned index = indices[level];
        uint64_t entry = table[index];
        if (entry & VMM_PAGE_PRESENT) {
            if (entry & ENTRY_HUGE) {
                rollback_map(space, changes, change_count);
                return 0;
            }
            uint64_t *next = table_from_physical(space, entry & ADDRESS_MASK);
            if (!next) {
                rollback_map(space, changes, change_count);
                return 0;
            }
            if ((entry & required) != required) {
                changes[change_count++] = (map_change_t) {
                    .table = table, .index = index, .original = entry,
                    .allocated_physical = 0
                };
                table[index] = entry | required;
            }
            table = next;
            continue;
        }

        uint64_t new_physical = space->alloc_page(space->context);
        if (!new_physical || (new_physical & (VMM_PAGE_SIZE - 1)) ||
            (new_physical & ~ADDRESS_MASK)) {
            if (new_physical) space->free_page(space->context, new_physical);
            rollback_map(space, changes, change_count);
            return 0;
        }
        uint64_t *next = table_from_physical(space, new_physical);
        if (!next) {
            space->free_page(space->context, new_physical);
            rollback_map(space, changes, change_count);
            return 0;
        }
        for (unsigned i = 0; i < 512; ++i) next[i] = 0;
        changes[change_count++] = (map_change_t) {
            .table = table, .index = index, .original = entry,
            .allocated_physical = new_physical
        };
        table[index] = (new_physical & ADDRESS_MASK) |
                       VMM_PAGE_PRESENT | required;
        table = next;
    }

    unsigned leaf_index = (unsigned)((virtual_address >> 12) & 0x1ff);
    if (table[leaf_index] & VMM_PAGE_PRESENT) {
        rollback_map(space, changes, change_count);
        return 0;
    }
    table[leaf_index] = (physical_address & ADDRESS_MASK) |
                        VMM_PAGE_PRESENT | flags;
    if (space->invalidate) space->invalidate(space->context, virtual_address);
    return 1;
}

int vmm_unmap_page(vmm_space_t *space, uint64_t virtual_address) {
    if (!space || !is_canonical(virtual_address) ||
        (virtual_address & (VMM_PAGE_SIZE - 1)))
        return 0;

    uint64_t *tables[4] = {0};
    uint64_t physical[4] = {0};
    const unsigned indices[4] = {
        (unsigned)((virtual_address >> 39) & 0x1ff),
        (unsigned)((virtual_address >> 30) & 0x1ff),
        (unsigned)((virtual_address >> 21) & 0x1ff),
        (unsigned)((virtual_address >> 12) & 0x1ff)
    };
    physical[0] = space->root_physical;
    tables[0] = table_from_physical(space, physical[0]);
    if (!tables[0]) return 0;

    for (unsigned level = 0; level < 3; ++level) {
        uint64_t entry = tables[level][indices[level]];
        if (!(entry & VMM_PAGE_PRESENT) || (entry & ENTRY_HUGE)) return 0;
        physical[level + 1] = entry & ADDRESS_MASK;
        tables[level + 1] = table_from_physical(space, physical[level + 1]);
        if (!tables[level + 1]) return 0;
    }
    if (!(tables[3][indices[3]] & VMM_PAGE_PRESENT)) return 0;

    tables[3][indices[3]] = 0;

    /* Lower-half tables belong to this address space. Upper-half kernel
       tables may be shared by every process, so never reclaim them here. */
    if (indices[0] < 256) {
        for (unsigned level = 3; level > 0; --level) {
            if (!table_is_empty(tables[level])) break;
            tables[level - 1][indices[level - 1]] = 0;
            space->free_page(space->context, physical[level]);
        }
    }

    if (space->invalidate) space->invalidate(space->context, virtual_address);
    return 1;
}

int vmm_translate(vmm_space_t *space, uint64_t virtual_address,
                  uint64_t *physical_address, uint64_t *flags) {
    if (!space || !is_canonical(virtual_address)) return 0;
    uint64_t *table = table_from_physical(space, space->root_physical);
    if (!table) return 0;
    const unsigned indices[4] = {
        (unsigned)((virtual_address >> 39) & 0x1ff),
        (unsigned)((virtual_address >> 30) & 0x1ff),
        (unsigned)((virtual_address >> 21) & 0x1ff),
        (unsigned)((virtual_address >> 12) & 0x1ff)
    };
    uint64_t effective = ENTRY_REQUIRED;
    int no_execute = 0;
    for (unsigned level = 0; level < 4; ++level) {
        uint64_t entry = table[indices[level]];
        if (!(entry & VMM_PAGE_PRESENT)) return 0;
        effective &= entry | ~ENTRY_REQUIRED;
        if (entry & VMM_PAGE_NO_EXEC) no_execute = 1;
        if (level != 3) {
            if (entry & ENTRY_HUGE) return 0;
            table = table_from_physical(space, entry & ADDRESS_MASK);
            if (!table) return 0;
            continue;
        }
        if (physical_address)
            *physical_address = (entry & ADDRESS_MASK) |
                                (virtual_address & (VMM_PAGE_SIZE - 1));
        if (flags)
            *flags = effective |
                     (entry & (VMM_PAGE_WRITE_THROUGH | VMM_PAGE_CACHE_DISABLE)) |
                     (no_execute ? VMM_PAGE_NO_EXEC : 0);
        return 1;
    }
    return 0;
}
