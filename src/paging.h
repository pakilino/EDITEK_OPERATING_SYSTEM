#ifndef EDITEK_PAGING_H
#define EDITEK_PAGING_H
#include <stdint.h>
#define VMM_PAGE_SIZE 4096ULL
#define VMM_PAGE_PRESENT 1ULL
#define VMM_PAGE_WRITABLE 2ULL
#define VMM_PAGE_USER 4ULL
#define VMM_PAGE_WRITE_THROUGH (1ULL<<3)
#define VMM_PAGE_CACHE_DISABLE (1ULL<<4)
#define VMM_PAGE_NO_EXEC (1ULL<<63)
typedef uint64_t(*vmm_alloc_page_fn)(void*);
typedef void(*vmm_free_page_fn)(void*,uint64_t);
typedef void*(*vmm_phys_to_virt_fn)(void*,uint64_t);
typedef void(*vmm_invalidate_fn)(void*,uint64_t);
typedef struct{uint64_t root_physical;void*context;vmm_alloc_page_fn alloc_page;vmm_free_page_fn free_page;vmm_phys_to_virt_fn phys_to_virt;vmm_invalidate_fn invalidate;}vmm_space_t;
/* NX mappings are rejected until the kernel has enabled EFER.NXE. */
void vmm_set_nx_enabled(int enabled);
int vmm_nx_enabled(void);
int vmm_space_init(vmm_space_t*,uint64_t,void*,vmm_alloc_page_fn,vmm_free_page_fn,vmm_phys_to_virt_fn,vmm_invalidate_fn);
int vmm_map_page(vmm_space_t*,uint64_t,uint64_t,uint64_t);
/* Map a page-aligned physical MMIO range with write-through/cache-disable attributes.
   The virtual range must be unused and remain within one canonical address half. */
int vmm_map_mmio_range(vmm_space_t*,uint64_t,uint64_t,uint64_t);
int vmm_unmap_page(vmm_space_t*,uint64_t);
int vmm_translate(vmm_space_t*,uint64_t,uint64_t*,uint64_t*);
#endif