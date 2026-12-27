#ifndef EDITEK_HEAP_H
#define EDITEK_HEAP_H

#include <stddef.h>
#include <stdint.h>

#define EDITEK_HEAP_ALIGNMENT 16u
#define EDITEK_HEAP_PAGE_SIZE 4096u

typedef int (*editek_heap_grow_fn)(void *context, uintptr_t virtual_base,
                                   size_t page_count);

typedef struct {
    uintptr_t base;
    size_t capacity;
    size_t committed;
    void *head;
    void *tail;
    void *context;
    editek_heap_grow_fn grow;
    int initialized;
} editek_heap_t;

int editek_heap_init(editek_heap_t *heap, uintptr_t base, size_t capacity,
                     void *context, editek_heap_grow_fn grow);
void *editek_heap_alloc(editek_heap_t *heap, size_t size);
void *editek_heap_calloc(editek_heap_t *heap, size_t count, size_t size);
void *editek_heap_realloc(editek_heap_t *heap, void *pointer, size_t size);
int editek_heap_free(editek_heap_t *heap, void *pointer);

/* Kernel-wide allocator, backed by the kernel's PMM and VMM. */
int kernel_heap_init(void *address_space);
void *kmalloc(size_t size);
void *kcalloc(size_t count, size_t size);
void *krealloc(void *pointer, size_t size);
void kfree(void *pointer);

#endif
