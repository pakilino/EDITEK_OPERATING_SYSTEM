#include <editek/syscall.h>
#include <editek/stdlib.h>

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
    char *loaded = (char *)editek_malloc(sizeof(saved));
    if (!loaded) return 4;
    if (editek_file_write("hello.txt", saved, sizeof(saved) - 1u) !=
        (int64_t)(sizeof(saved) - 1u)) {
        editek_free(loaded);
        return 5;
    }
    if (editek_file_read("hello.txt", loaded, sizeof(saved)) !=
        (int64_t)(sizeof(saved) - 1u)) {
        editek_free(loaded);
        return 6;
    }
    for (size_t i = 0; i < sizeof(saved) - 1u; ++i) {
        if (loaded[i] != saved[i]) {
            editek_free(loaded);
            return 7;
        }
    }
    editek_free(loaded);

    edi_file_entry_t files[4];
    int64_t file_count = editek_file_list(files, 4u);
    if (file_count < 1 || file_count > 4) return 8;
    static const char expected_name[] = "hello.txt";
    int found = 0;
    for (size_t i = 0; i < (size_t)file_count; ++i) {
        size_t j = 0;
        while (expected_name[j] && files[i].name[j] == expected_name[j]) ++j;
        if (!expected_name[j] && !files[i].name[j] &&
            files[i].size == sizeof(saved) - 1u)
            found = 1;
    }
    if (!found) return 9;
    return application_calls == 2u ? 0 : 10;
}
