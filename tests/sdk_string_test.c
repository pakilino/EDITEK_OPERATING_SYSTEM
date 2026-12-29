#include <assert.h>
#include <string.h>
#include <stddef.h>

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main(void) {
    char text[32];
    CHECK(strcpy(text, "EDITEK") == text);
    assert(strlen(text) == 6u);
    assert(strcmp(text, "EDITEK") == 0);
    assert(strncmp(text, "EDIX", 3u) == 0);
    assert(strcat(text, " OS") == text);
    assert(strcmp(text, "EDITEK OS") == 0);
    assert(strchr(text, 'O') == &text[7]);
    assert(strrchr(text, 'E') == &text[4]);

    char overlap[16] = "123456";
    memmove(overlap + 2, overlap, 6u);
    assert(memcmp(overlap, "12123456", 8u) == 0);
    memmove(overlap, overlap + 2, 6u);
    assert(memcmp(overlap, "123456", 6u) == 0);

    char padded[8];
    memset(padded, 0x5A, sizeof(padded));
    assert(padded[0] == 0x5A && padded[7] == 0x5A);
    strncpy(padded, "OS", sizeof(padded));
    assert(padded[0] == 'O' && padded[1] == 'S' && padded[2] == 0);
    assert(memcmp(padded, "OS", 3u) == 0);
    const char *literal = "EDITEK";
    assert(strchr(literal, 0) == literal + 6);
    char high_byte[] = {(char)0x80, (char)0xFE, 0};
    assert(strchr(high_byte, 0x80) == high_byte);
    assert(strrchr(high_byte, 0xFE) == high_byte + 1);
    return 0;
}
