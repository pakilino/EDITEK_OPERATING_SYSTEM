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
    return application_calls == 2u ? 0 : 4;
}
