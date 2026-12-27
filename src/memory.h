#ifndef EDITEK_MEMORY_H
#define EDITEK_MEMORY_H

#include <stddef.h>
#include <stdint.h>
#include "limine.h"

/* Physical page allocator: 4 KiB pages, tracking physical addresses up to 64 GiB. */
int pmm_init(const struct limine_memmap_response *memory_map, uint64_t hhdm_offset);
uint64_t pmm_alloc_page(void);
int pmm_free_page(uint64_t physical_address);
uint64_t pmm_free_count(void);
void *pmm_phys_to_virt(uint64_t physical_address);

#endif
