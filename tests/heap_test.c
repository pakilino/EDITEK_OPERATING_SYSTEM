#include "heap.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ARENA_BYTES (64u * 1024u)
static union {
    max_align_t alignment;
    unsigned char bytes[ARENA_BYTES];
} arena;
static size_t grown;

static int grow(void *context, uintptr_t base, size_t pages) {
    (void)context;
    uintptr_t start = (uintptr_t)arena.bytes;
    if (base != start + grown || pages > (ARENA_BYTES - grown) / EDITEK_HEAP_PAGE_SIZE)
        return 0;
    size_t bytes = pages * EDITEK_HEAP_PAGE_SIZE;
    memset((void *)base, 0, bytes);
    grown += bytes;
    return 1;
}

int main(void) {
    editek_heap_t heap;
    assert(editek_heap_init(&heap, (uintptr_t)arena.bytes, ARENA_BYTES, 0, grow));

    unsigned char *a = editek_heap_alloc(&heap, 37);
    unsigned char *b = editek_heap_calloc(&heap, 12, 8);
    assert(a && b && ((uintptr_t)a % EDITEK_HEAP_ALIGNMENT) == 0);
    for (size_t i = 0; i < 37; ++i) a[i] = (unsigned char)(i + 1);
    for (size_t i = 0; i < 96; ++i) assert(b[i] == 0);
    assert(!editek_heap_free(&heap, (void *)(b + 1)));
    assert(editek_heap_free(&heap, a));
    assert(!editek_heap_free(&heap, a));
    assert(editek_heap_free(&heap, b));

    unsigned char *large = editek_heap_alloc(&heap, 9000);
    assert(large && heap.committed >= 3 * EDITEK_HEAP_PAGE_SIZE);
    for (size_t i = 0; i < 9000; ++i) large[i] = (unsigned char)(i & 0xffu);
    unsigned char *larger = editek_heap_realloc(&heap, large, 14000);
    assert(larger);
    for (size_t i = 0; i < 9000; ++i)
        assert(larger[i] == (unsigned char)(i & 0xffu));
    unsigned char *smaller = editek_heap_realloc(&heap, larger, 128);
    assert(smaller == larger);
    assert(editek_heap_free(&heap, smaller));

    void *joined_a = editek_heap_alloc(&heap, 1000);
    void *joined_b = editek_heap_alloc(&heap, 1000);
    assert(joined_a && joined_b);
    assert(editek_heap_free(&heap, joined_a));
    assert(editek_heap_free(&heap, joined_b));
    void *joined = editek_heap_alloc(&heap, 2300);
    assert(joined);

    assert(!editek_heap_calloc(&heap, SIZE_MAX, 2));
    assert(!editek_heap_alloc(&heap, ARENA_BYTES * 2u));
    assert(editek_heap_free(&heap, 0));
    puts("EDITEK HEAP TEST: PASS");
    return 0;
}
