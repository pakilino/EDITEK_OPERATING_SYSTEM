#include <editek/stdlib.h>
#include <stddef.h>
#include <stdint.h>

typedef struct __attribute__((aligned(16))) editek_heap_block {
    size_t size;
    struct editek_heap_block *next;
    uint32_t free;
    uint32_t reserved;
} editek_heap_block_t;

extern void *editek_heap_sbrk(size_t increment);

static editek_heap_block_t *heap_first;
static editek_heap_block_t *heap_last;
static volatile uint32_t heap_lock;

static void lock_heap(void) {
    while (__sync_lock_test_and_set(&heap_lock, 1u)) { }
}

static void unlock_heap(void) {
    __sync_lock_release(&heap_lock);
}

static int align_size(size_t requested, size_t *aligned) {
    if (requested > SIZE_MAX - 15u) return 0;
    if (!requested) requested = 1u;
    *aligned = (requested + 15u) & ~(size_t)15u;
    return 1;
}

static editek_heap_block_t *find_block(void *pointer) {
    for (editek_heap_block_t *block = heap_first; block; block = block->next)
        if ((void *)(block + 1) == pointer) return block;
    return NULL;
}

static void *allocate_locked(size_t size) {
    for (editek_heap_block_t *block = heap_first; block; block = block->next) {
        if (!block->free || block->size < size) continue;
        if (block->size - size >= sizeof(*block) + 16u) {
            editek_heap_block_t *split = (editek_heap_block_t *)
                ((uint8_t *)(block + 1) + size);
            split->size = block->size - size - sizeof(*block);
            split->next = block->next;
            split->free = 1;
            split->reserved = 0;
            block->next = split;
            if (heap_last == block) heap_last = split;
            block->size = size;
        }
        block->free = 0;
        return block + 1;
    }

    void *region = editek_heap_sbrk(sizeof(editek_heap_block_t) + size);
    if (!region || region == (void *)(uintptr_t)-1) return NULL;
    editek_heap_block_t *block = (editek_heap_block_t *)region;
    block->size = size;
    block->next = NULL;
    block->free = 0;
    block->reserved = 0;
    if (heap_last) heap_last->next = block;
    else heap_first = block;
    heap_last = block;
    return block + 1;
}

static void release_locked(editek_heap_block_t *block) {
    block->free = 1;
    editek_heap_block_t *current = heap_first;
    while (current && current->next) {
        editek_heap_block_t *next = current->next;
        if (current->free && next->free) {
            current->size += sizeof(*current) + next->size;
            current->next = next->next;
            if (heap_last == next) heap_last = current;
        } else {
            current = current->next;
        }
    }
}

void *editek_malloc(size_t size) {
    size_t aligned;
    if (!align_size(size, &aligned)) return NULL;
    lock_heap();
    void *result = allocate_locked(aligned);
    unlock_heap();
    return result;
}

void editek_free(void *pointer) {
    if (!pointer) return;
    lock_heap();
    editek_heap_block_t *block = find_block(pointer);
    if (block && !block->free) release_locked(block);
    unlock_heap();
}

void *editek_calloc(size_t count, size_t size) {
    if (count && size > SIZE_MAX / count) return NULL;
    size_t total = count * size;
    void *pointer = editek_malloc(total);
    if (!pointer) return NULL;
    uint8_t *bytes = (uint8_t *)pointer;
    for (size_t i = 0; i < total; ++i) bytes[i] = 0;
    return pointer;
}

void *editek_realloc(void *pointer, size_t size) {
    if (!pointer) return editek_malloc(size);
    if (!size) {
        editek_free(pointer);
        return NULL;
    }

    size_t aligned;
    if (!align_size(size, &aligned)) return NULL;
    lock_heap();
    editek_heap_block_t *block = find_block(pointer);
    if (!block || block->free) {
        unlock_heap();
        return NULL;
    }
    if (aligned <= block->size) {
        unlock_heap();
        return pointer;
    }

    void *replacement = allocate_locked(aligned);
    if (!replacement) {
        unlock_heap();
        return NULL;
    }
    uint8_t *destination = (uint8_t *)replacement;
    const uint8_t *source = (const uint8_t *)pointer;
    for (size_t i = 0; i < block->size; ++i) destination[i] = source[i];
    release_locked(block);
    unlock_heap();
    return replacement;
}
