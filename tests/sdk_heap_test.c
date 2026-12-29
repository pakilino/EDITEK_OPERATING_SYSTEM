#include <editek/stdlib.h>
#include <assert.h>
#include <stddef.h>
#include <stdint.h>

static uint8_t arena[65536] __attribute__((aligned(4096)));
static size_t arena_used;

void *editek_heap_sbrk(size_t increment) {
    if (increment > sizeof(arena) - arena_used)
        return (void *)(uintptr_t)-1;
    void *old = arena + arena_used;
    arena_used += increment;
    return old;
}

int main(void) {
    uint8_t *first = (uint8_t *)editek_malloc(40);
    uint8_t *second = (uint8_t *)editek_malloc(24);
    assert(first && second);
    assert(((uintptr_t)first & 15u) == 0);
    assert(((uintptr_t)second & 15u) == 0);
    for (size_t i = 0; i < 40; ++i) first[i] = (uint8_t)(i + 1u);

    editek_free(first);
    uint8_t *reused = (uint8_t *)editek_malloc(16);
    assert(reused == first);
    editek_free(second);
    editek_free(reused);

    uint8_t *zeroed = (uint8_t *)editek_calloc(8, 4);
    assert(zeroed);
    for (size_t i = 0; i < 32; ++i) assert(zeroed[i] == 0);
    zeroed[0] = 0xA5;
    zeroed[31] = 0x5A;

    uint8_t *grown = (uint8_t *)editek_realloc(zeroed, 128);
    assert(grown);
    assert(grown[0] == 0xA5 && grown[31] == 0x5A);
    for (size_t i = 32; i < 128; ++i) grown[i] = (uint8_t)i;
    editek_free(grown);
    editek_free((void *)(uintptr_t)0x1234u);
    assert(editek_calloc(SIZE_MAX, 2) == NULL);
    assert(editek_malloc(131072u) == NULL);
    return 0;
}
