#include <editek/syscall.h>

int main(void) {
    static const char message[] = "Hello from an EDITEK application!\n";
    (void)editek_write(message, sizeof(message) - 1u);
    return 0;
}
