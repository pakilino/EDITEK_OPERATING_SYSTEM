#ifndef EDITEK_STDLIB_H
#define EDITEK_STDLIB_H

#include <stddef.h>

void *editek_malloc(size_t size);
void editek_free(void *pointer);
void *editek_calloc(size_t count, size_t size);
void *editek_realloc(void *pointer, size_t size);

#endif
