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
/* Allocate/release physically contiguous pages wholly below max_address (exclusive). */
uint64_t pmm_alloc_contiguous_pages(size_t page_count, uint64_t max_address);
int pmm_free_contiguous_pages(uint64_t physical_address, size_t page_count);
int pmm_free_page(uint64_t physical_address);
uint64_t pmm_free_count(void);
void *pmm_phys_to_virt(uint64_t physical_address);

#endif
