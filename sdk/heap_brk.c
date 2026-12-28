#include <editek/syscall.h>

void *editek_heap_sbrk(size_t increment) {
    return editek_sbrk(increment);
}
