#include "heap.h"
#include "paging.h"
#include <stdint.h>

#define HEAP_BLOCK_MAGIC 0x45444850u
#define HEAP_ARENA_BASE 0xffffc00000000000ULL
#define HEAP_ARENA_SIZE (256ULL * 1024ULL * 1024ULL)

typedef struct heap_block {
    size_t size;
    uint32_t magic;
    uint8_t free;
    uint8_t reserved[3];
    struct heap_block *previous;
    struct heap_block *next;
} heap_block_t;

#define HEADER_SIZE ((sizeof(heap_block_t) + (EDITEK_HEAP_ALIGNMENT - 1u)) & ~(size_t)(EDITEK_HEAP_ALIGNMENT - 1u))

static editek_heap_t kernel_heap;
static int kernel_heap_ready;

static int add_overflow_size(size_t a, size_t b, size_t *result) {
    if (a > SIZE_MAX - b) return 1;
    *result = a + b;
    return 0;
}

static int align_size(size_t value, size_t *result) {
    size_t extra = EDITEK_HEAP_ALIGNMENT - 1u;
    if (value > SIZE_MAX - extra) return 0;
    *result = (value + extra) & ~extra;
    return 1;
}

static void bytes_zero(void *pointer, size_t count) {
    unsigned char *p = (unsigned char *)pointer;
    for (size_t i = 0; i < count; ++i) p[i] = 0;
}

static void bytes_copy(void *destination, const void *source, size_t count) {
    unsigned char *d = (unsigned char *)destination;
    const unsigned char *s = (const unsigned char *)source;
    for (size_t i = 0; i < count; ++i) d[i] = s[i];
}

static heap_block_t *find_pointer(editek_heap_t *heap, void *pointer) {
    for (heap_block_t *block = (heap_block_t *)heap->head;
         block; block = block->next) {
        if ((void *)((uintptr_t)block + HEADER_SIZE) == pointer)
            return block;
    }
    return 0;
}

static void merge_next(heap_block_t *block) {
    heap_block_t *next = block->next;
    if (!next || !next->free || next->magic != HEAP_BLOCK_MAGIC) return;
    if (block->size > SIZE_MAX - HEADER_SIZE - next->size) return;
    block->size += HEADER_SIZE + next->size;
    block->next = next->next;
    if (block->next) block->next->previous = block;
}

static int grow_heap(editek_heap_t *heap, size_t minimum_bytes) {
    size_t required;
    if (add_overflow_size(minimum_bytes, HEADER_SIZE, &required)) return 0;
    size_t pages = required / EDITEK_HEAP_PAGE_SIZE;
    if (required % EDITEK_HEAP_PAGE_SIZE) ++pages;
    if (!pages) pages = 1;
    if (pages > SIZE_MAX / EDITEK_HEAP_PAGE_SIZE) return 0;
    size_t bytes = pages * EDITEK_HEAP_PAGE_SIZE;
    if (heap->committed > heap->capacity ||
        bytes > heap->capacity - heap->committed)
        return 0;

    uintptr_t start = heap->base + heap->committed;
    if (start < heap->base || !heap->grow(heap->context, start, pages))
        return 0;

    heap_block_t *block = (heap_block_t *)start;
    block->size = bytes - HEADER_SIZE;
    block->magic = HEAP_BLOCK_MAGIC;
    block->free = 1;
    block->reserved[0] = block->reserved[1] = block->reserved[2] = 0;
    block->previous = (heap_block_t *)heap->tail;
    block->next = 0;
    if (block->previous) {
        block->previous->next = block;
        if (block->previous->free) {
            merge_next(block->previous);
            heap->tail = block->previous;
        } else {
            heap->tail = block;
        }
    } else {
        heap->head = block;
        heap->tail = block;
    }
    heap->committed += bytes;
    return 1;
}

int editek_heap_init(editek_heap_t *heap, uintptr_t base, size_t capacity,
                     void *context, editek_heap_grow_fn grow) {
    if (!heap || !base || (base & (EDITEK_HEAP_ALIGNMENT - 1u)) ||
        capacity < EDITEK_HEAP_PAGE_SIZE ||
        (capacity % EDITEK_HEAP_PAGE_SIZE) || !grow ||
        base > UINTPTR_MAX - capacity)
        return 0;
    heap->base = base;
    heap->capacity = capacity;
    heap->committed = 0;
    heap->head = 0;
    heap->tail = 0;
    heap->context = context;
    heap->grow = grow;
    heap->initialized = 1;
    if (!grow_heap(heap, 1)) {
        heap->initialized = 0;
        return 0;
    }
    return 1;
}

void *editek_heap_alloc(editek_heap_t *heap, size_t size) {
    if (!heap || !heap->initialized) return 0;
    if (!size) size = 1;
    size_t aligned;
    if (!align_size(size, &aligned)) return 0;

    for (;;) {
        for (heap_block_t *block = (heap_block_t *)heap->head;
             block; block = block->next) {
            if (!block->free || block->magic != HEAP_BLOCK_MAGIC ||
                block->size < aligned)
                continue;
            size_t remainder = block->size - aligned;
            if (remainder >= HEADER_SIZE + EDITEK_HEAP_ALIGNMENT) {
                heap_block_t *split = (heap_block_t *)
                    ((uintptr_t)block + HEADER_SIZE + aligned);
                split->size = remainder - HEADER_SIZE;
                split->magic = HEAP_BLOCK_MAGIC;
                split->free = 1;
                split->reserved[0] = split->reserved[1] = split->reserved[2] = 0;
                split->previous = block;
                split->next = block->next;
                if (split->next) split->next->previous = split;
                else heap->tail = split;
                block->next = split;
                block->size = aligned;
            }
            block->free = 0;
            return (void *)((uintptr_t)block + HEADER_SIZE);
        }
        if (!grow_heap(heap, aligned)) return 0;
    }
}

void *editek_heap_calloc(editek_heap_t *heap, size_t count, size_t size) {
    if (size && count > SIZE_MAX / size) return 0;
    size_t total = count * size;
    void *result = editek_heap_alloc(heap, total);
    if (result) bytes_zero(result, total);
    return result;
}

int editek_heap_free(editek_heap_t *heap, void *pointer) {
    if (!heap || !heap->initialized) return 0;
    if (!pointer) return 1;
    uintptr_t address = (uintptr_t)pointer;
    if (address < heap->base + HEADER_SIZE ||
        address >= heap->base + heap->committed)
        return 0;
    heap_block_t *block = find_pointer(heap, pointer);
    if (!block || block->magic != HEAP_BLOCK_MAGIC || block->free) return 0;
    block->free = 1;
    merge_next(block);
    if (block->previous && block->previous->free) {
        block = block->previous;
        merge_next(block);
    }
    if (!block->next) heap->tail = block;
    return 1;
}

void *editek_heap_realloc(editek_heap_t *heap, void *pointer, size_t size) {
    if (!pointer) return editek_heap_alloc(heap, size);
    if (!size) {
        (void)editek_heap_free(heap, pointer);
        return 0;
    }
    if (!heap || !heap->initialized) return 0;
    heap_block_t *block = find_pointer(heap, pointer);
    if (!block || block->magic != HEAP_BLOCK_MAGIC || block->free) return 0;
    size_t aligned;
    if (!align_size(size, &aligned)) return 0;

    if (block->size >= aligned) {
        size_t remainder = block->size - aligned;
        if (remainder >= HEADER_SIZE + EDITEK_HEAP_ALIGNMENT) {
            heap_block_t *split = (heap_block_t *)
                ((uintptr_t)block + HEADER_SIZE + aligned);
            split->size = remainder - HEADER_SIZE;
            split->magic = HEAP_BLOCK_MAGIC;
            split->free = 1;
            split->reserved[0] = split->reserved[1] = split->reserved[2] = 0;
            split->previous = block;
            split->next = block->next;
            if (split->next) split->next->previous = split;
            else heap->tail = split;
            block->next = split;
            block->size = aligned;
            merge_next(split);
        }
        return pointer;
    }

    if (block->next && block->next->free &&
        block->size <= SIZE_MAX - HEADER_SIZE - block->next->size &&
        block->size + HEADER_SIZE + block->next->size >= aligned) {
        merge_next(block);
        size_t remainder = block->size - aligned;
        if (remainder >= HEADER_SIZE + EDITEK_HEAP_ALIGNMENT) {
            heap_block_t *split = (heap_block_t *)
                ((uintptr_t)block + HEADER_SIZE + aligned);
            split->size = remainder - HEADER_SIZE;
            split->magic = HEAP_BLOCK_MAGIC;
            split->free = 1;
            split->reserved[0] = split->reserved[1] = split->reserved[2] = 0;
            split->previous = block;
            split->next = block->next;
            if (split->next) split->next->previous = split;
            else heap->tail = split;
            block->next = split;
            block->size = aligned;
        }
        return pointer;
    }

    void *replacement = editek_heap_alloc(heap, size);
    if (!replacement) return 0;
    bytes_copy(replacement, pointer, block->size);
    (void)editek_heap_free(heap, pointer);
    return replacement;
}

