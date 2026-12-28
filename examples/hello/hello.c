#include <editek/syscall.h>

static volatile unsigned long long application_calls;

int main(void) {
    ++application_calls;
    static const char message[] = "Hello from an EDITEK application!\n";
    (void)editek_write(message, sizeof(message) - 1u);
    return 0;
}
