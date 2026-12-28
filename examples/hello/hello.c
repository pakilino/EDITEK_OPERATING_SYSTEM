#include <editek/syscall.h>

static volatile unsigned long long application_calls;

int main(void) {
    ++application_calls;
    static const char message[] = "Hello from an EDITEK application!\n";
    (void)editek_write(message, sizeof(message) - 1u);

    int descriptor = editek_open("/SYSTEM/README.TXT", EDI_OPEN_READ);
    if (descriptor >= 0) {
        char file_text[96];
        int64_t bytes = editek_read(descriptor, file_text,
                                    sizeof(file_text) - 1u);
        if (bytes > 0) {
            file_text[bytes] = 0;
            (void)editek_write(file_text, (size_t)bytes);
        }
        (void)editek_close(descriptor);
    }
    return 0;
}
