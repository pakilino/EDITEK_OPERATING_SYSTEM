#include "kheap.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
    assert(kheap_free_bytes() == 0);
    assert(kheap_init());
    size_t initial = kheap_free_bytes();
    assert(initial > 200000u);
    assert(kheap_alloc(0) == 0);

    void *a = kheap_alloc(100);
    void *b = kheap_alloc(300);
    void *c = kheap_alloc(700);
    assert(a && b && c);
    assert(((uintptr_t)a % KHEAP_ALIGNMENT) == 0);
    assert(((uintptr_t)b % KHEAP_ALIGNMENT) == 0);
    assert(((uintptr_t)c % KHEAP_ALIGNMENT) == 0);
    assert(kheap_used_bytes() > 0);
    assert(kheap_free(a));
    assert(!kheap_free(a));
    assert(!kheap_free((void *)(uintptr_t)0x1234));
    assert(kheap_free(b));
    assert(kheap_free(c));
    assert(kheap_used_bytes() == 0);
    assert(kheap_free_bytes() == initial);

    void *whole = kheap_alloc(initial);
    assert(whole != 0);
    assert(kheap_alloc(16) == 0);
    assert(kheap_free(whole));
    assert(kheap_free_bytes() == initial);

    puts("EDITEK kheap tests passed");
    return 0;
}
