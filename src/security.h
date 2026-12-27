#ifndef EDITEK_SECURITY_H
#define EDITEK_SECURITY_H
#include <stddef.h>
int editek_safe_copy(char *destination, size_t capacity, const char *source);
int editek_constant_time_equal(const void *a, const void *b, size_t length);
void editek_secure_zero(void *memory, size_t length);
#endif
