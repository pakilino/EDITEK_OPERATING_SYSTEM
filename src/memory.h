#ifndef EDITEK_MEMORY_H
#define EDITEK_MEMORY_H

#include <stddef.h>
#include <stdint.h>
#include "limine.h"

/* Physical allocator: 4 KiB pages, tracking physical addresses up to 64 GiB. */
#define PMM_PAGE_SIZE 4096ULL
#define PMM_MAX_PHYS_BYTES (64ULL * 1024ULL * 1024ULL * 1024ULL)

int pmm_init(const struct limine_memmap_response *memory_map, uint64_t hhdm_offset);
uint64_t pmm_alloc_page(void);
/* Allocate a page whose complete physical range is below the limit. */
uint64_t pmm_alloc_page_below(uint64_t exclusive_physical_limit);
int pmm_free_page(uint64_t physical_address);
uint64_t pmm_free_count(void);
void *pmm_phys_to_virt(uint64_t physical_address);

#endif
