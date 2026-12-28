#include <stdlib.h>
#include <editek/stdlib.h>
#include <limits.h>

void *malloc(size_t size) {
    return editek_malloc(size);
}

void free(void *pointer) {
    editek_free(pointer);
}

void *calloc(size_t count, size_t size) {
    return editek_calloc(count, size);
}

void *realloc(void *pointer, size_t size) {
    return editek_realloc(pointer, size);
}

int abs(int value) {
    return value < 0 ? -value : value;
}

int atoi(const char *text) {
    int sign = 1;
    int value = 0;
    while (*text == ' ' || *text == '\t' || *text == '\n' ||
           *text == '\r' || *text == '\f' || *text == '\v')
        ++text;
    if (*text == '+' || *text == '-') {
        if (*text == '-') sign = -1;
        ++text;
    }
    while (*text >= '0' && *text <= '9') {
        int digit = *text - '0';
        if (value > (INT_MAX - digit) / 10) return sign > 0 ? INT_MAX : INT_MIN;
        value = value * 10 + digit;
        ++text;
    }
    return sign * value;
}
