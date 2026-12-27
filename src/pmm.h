#ifndef EDITEK_PMM_H
#define EDITEK_PMM_H

#include <stdint.h>
#include "limine.h"

/* 4 KiB pages; this bootstrap allocator tracks the first 4 GiB only. */
#define PMM_PAGE_SIZE 4096ULL
#define PMM_MAX_PHYSICAL_BYTES (4ULL * 1024ULL * 1024ULL * 1024ULL)

int pmm_init(const struct limine_memmap_response *memory_map);
uint64_t pmm_alloc_page(void);
int pmm_free_page(uint64_t physical_address);
uint64_t pmm_total_free_pages(void);
uint64_t pmm_total_usable_pages(void);

#endif
