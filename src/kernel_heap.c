#include "heap.h"
#include "paging.h"
#include <stdint.h>
#include <stddef.h>

#define HEAP_ARENA_BASE 0xffffc00000000000ULL
#define HEAP_ARENA_SIZE (256ULL * 1024ULL * 1024ULL)

static editek_heap_t kernel_heap;
static int kernel_heap_ready;

static void bytes_zero(void *pointer, size_t count) {
    unsigned char *p = (unsigned char *)pointer;
    for (size_t i = 0; i < count; ++i) p[i] = 0;
}

extern uint64_t pmm_alloc_page(void);
extern int pmm_free_page(uint64_t physical_address);
extern void *pmm_phys_to_virt(uint64_t physical_address);

/* The heap's growth callback maps zeroed physical pages into a dedicated VA arena. */
static int kernel_heap_grow(void *context, uintptr_t virtual_base,
                            size_t page_count) {
    void *space = context;
    if (!space || !page_count ||
        page_count > SIZE_MAX / EDITEK_HEAP_PAGE_SIZE)
        return 0;
    size_t mapped = 0;
    for (size_t i = 0; i < page_count; ++i) {
        uintptr_t va = virtual_base + i * EDITEK_HEAP_PAGE_SIZE;
        uint64_t existing;
        if (va < virtual_base || vmm_translate(space, va, &existing, 0))
            goto rollback;
    }
    for (; mapped < page_count; ++mapped) {
        uintptr_t va = virtual_base + mapped * EDITEK_HEAP_PAGE_SIZE;
        uint64_t physical = pmm_alloc_page();
        if (!physical) goto rollback;
        void *direct = pmm_phys_to_virt(physical);
        if (!direct) {
            (void)pmm_free_page(physical);
            goto rollback;
        }
        bytes_zero(direct, EDITEK_HEAP_PAGE_SIZE);
        if (!vmm_map_page(space, va, physical, VMM_PAGE_WRITABLE)) {
            (void)pmm_free_page(physical);
            goto rollback;
        }
    }
    return 1;

rollback:
    while (mapped) {
        --mapped;
        uintptr_t va = virtual_base + mapped * EDITEK_HEAP_PAGE_SIZE;
        uint64_t physical = 0;
        if (vmm_translate(space, va, &physical, 0)) {
            (void)vmm_unmap_page(space, va);
            (void)pmm_free_page(physical & ~(uint64_t)(EDITEK_HEAP_PAGE_SIZE - 1u));
        }
    }
    return 0;
}

int kernel_heap_init(void *address_space) {
    if (kernel_heap_ready) return 1;
    if (!editek_heap_init(&kernel_heap, (uintptr_t)HEAP_ARENA_BASE,
                          (size_t)HEAP_ARENA_SIZE, address_space,
                          kernel_heap_grow))
        return 0;
    kernel_heap_ready = 1;
    return 1;
}

void *kmalloc(size_t size) {
    return kernel_heap_ready ? editek_heap_alloc(&kernel_heap, size) : 0;
}
void *kcalloc(size_t count, size_t size) {
    return kernel_heap_ready ? editek_heap_calloc(&kernel_heap, count, size) : 0;
}
void *krealloc(void *pointer, size_t size) {
    return kernel_heap_ready ? editek_heap_realloc(&kernel_heap, pointer, size) : 0;
}
void kfree(void *pointer) {
    if (kernel_heap_ready) (void)editek_heap_free(&kernel_heap, pointer);
}
