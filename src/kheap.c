#include "kheap.h"

#define KHEAP_MAGIC 0x45444850u

typedef struct heap_block {
    size_t size;
    uint32_t magic;
    uint8_t is_free;
    uint8_t reserved[3];
} heap_block_t;

static uint8_t arena[KHEAP_ARENA_SIZE] __attribute__((aligned(KHEAP_ALIGNMENT)));
static int heap_ready;
static size_t free_bytes;
static size_t used_bytes;

static size_t align_up(size_t value) {
    return (value + (KHEAP_ALIGNMENT - 1u)) & ~(size_t)(KHEAP_ALIGNMENT - 1u);
}

static heap_block_t *first_block(void) {
    return (heap_block_t *)(void *)arena;
}

int kheap_init(void) {
    if (KHEAP_ARENA_SIZE <= sizeof(heap_block_t) + KHEAP_ALIGNMENT)
        return 0;
    heap_block_t *block = first_block();
    block->size = KHEAP_ARENA_SIZE - sizeof(*block);
    block->magic = KHEAP_MAGIC;
    block->is_free = 1;
    block->reserved[0] = block->reserved[1] = block->reserved[2] = 0;
    free_bytes = block->size;
    used_bytes = 0;
    heap_ready = 1;
    return 1;
}

void *kheap_alloc(size_t size) {
    if (!heap_ready || size == 0 || size > KHEAP_ARENA_SIZE)
        return 0;
    if (size > (size_t)-1 - (KHEAP_ALIGNMENT - 1u))
        return 0;
    size_t wanted = align_up(size);

    uint8_t *cursor = arena;
    uint8_t *limit = arena + KHEAP_ARENA_SIZE;
    while ((size_t)(limit - cursor) >= sizeof(heap_block_t)) {
        heap_block_t *block = (heap_block_t *)(void *)cursor;
        if (block->magic != KHEAP_MAGIC ||
            block->size > (size_t)(limit - cursor - sizeof(*block)))
            return 0;

        if (block->is_free && block->size >= wanted) {
            size_t remainder = block->size - wanted;
            if (remainder >= sizeof(heap_block_t) + KHEAP_ALIGNMENT) {
                heap_block_t *split = (heap_block_t *)(void *)(
                    cursor + sizeof(*block) + wanted);
                split->size = remainder - sizeof(*split);
                split->magic = KHEAP_MAGIC;
                split->is_free = 1;
                split->reserved[0] = split->reserved[1] =
                    split->reserved[2] = 0;
                block->size = wanted;
            }
            block->is_free = 0;
            free_bytes -= block->size;
            if (remainder >= sizeof(heap_block_t) + KHEAP_ALIGNMENT)
                free_bytes -= sizeof(heap_block_t);
            used_bytes += block->size;
            return cursor + sizeof(*block);
        }
        cursor += sizeof(*block) + block->size;
    }
    return 0;
}

int kheap_free(void *pointer) {
    if (!heap_ready || !pointer)
        return 0;

    uintptr_t target = (uintptr_t)pointer;
    uintptr_t begin = (uintptr_t)arena;
    uintptr_t end = begin + KHEAP_ARENA_SIZE;
    if (target < begin + sizeof(heap_block_t) || target >= end ||
        (target & (KHEAP_ALIGNMENT - 1u)) != 0)
        return 0;

    uint8_t *cursor = arena;
    uint8_t *limit = arena + KHEAP_ARENA_SIZE;
    heap_block_t *found = 0;
    while (cursor + sizeof(heap_block_t) <= limit) {
        heap_block_t *block = (heap_block_t *)(void *)cursor;
        if (block->magic != KHEAP_MAGIC ||
            block->size > (size_t)(limit - cursor - sizeof(*block)))
            return 0;
        if ((uintptr_t)(cursor + sizeof(*block)) == target) {
            found = block;
            break;
        }
        cursor += sizeof(*block) + block->size;
    }
    if (!found || found->is_free)
        return 0;

    found->is_free = 1;
    used_bytes -= found->size;
    free_bytes += found->size;

    /* Coalesce adjacent free blocks to reduce fragmentation. */
    cursor = arena;
    while (cursor + sizeof(heap_block_t) <= limit) {
        heap_block_t *block = (heap_block_t *)(void *)cursor;
        uint8_t *next_address = cursor + sizeof(*block) + block->size;
        if ((size_t)(limit - next_address) < sizeof(heap_block_t))
            break;
        heap_block_t *next = (heap_block_t *)(void *)next_address;
        if (block->is_free && next->magic == KHEAP_MAGIC && next->is_free) {
            block->size += sizeof(*next) + next->size;
            free_bytes += sizeof(*next);
            next->magic = 0;
            continue;
        }
        cursor = next_address;
    }
    return 1;
}

size_t kheap_free_bytes(void) {
    return heap_ready ? free_bytes : 0;
}

size_t kheap_used_bytes(void) {
    return heap_ready ? used_bytes : 0;
}
