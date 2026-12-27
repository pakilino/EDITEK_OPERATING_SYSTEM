#ifndef EDITEK_KHEAP_H
#define EDITEK_KHEAP_H

#include <stddef.h>
#include <stdint.h>

/* Bootstrap heap backed by a fixed, 16-byte-aligned static arena.
 * This is a validation stage; it is not yet connected to virtual memory/PMM.
 */
#define KHEAP_ARENA_SIZE (256u * 1024u)
#define KHEAP_ALIGNMENT 16u

int kheap_init(void);
void *kheap_alloc(size_t size);
int kheap_free(void *pointer);
size_t kheap_free_bytes(void);
size_t kheap_used_bytes(void);

#endif
