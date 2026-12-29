#include <editek/syscall.h>

static volatile uint64_t application_calls = 1u;

int main(void) {
    ++application_calls;
    static const char message[] = "Hello from an EDITEK native application!\n";

    if (editek_getpid() <= 0) return 1;
    if (editek_write(message, sizeof(message) - 1u) !=
        (int64_t)(sizeof(message) - 1u))
        return 2;
    if (editek_yield() < 0) return 3;

    static const char saved[] = "Hello from the private app data directory.\n";
    char loaded[sizeof(saved)] = {0};
    if (editek_file_write("hello.txt", saved, sizeof(saved) - 1u) !=
        (int64_t)(sizeof(saved) - 1u))
        return 4;
    if (editek_file_read("hello.txt", loaded, sizeof(loaded)) !=
        (int64_t)(sizeof(saved) - 1u))
        return 5;
    for (size_t i = 0; i < sizeof(saved) - 1u; ++i)
        if (loaded[i] != saved[i]) return 6;
    return application_calls == 2u ? 0 : 7;
}
