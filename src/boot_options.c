#include "boot_options.h"
#include <stddef.h>

static int is_space(char value) {
    return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

int editek_cmdline_has_option(const char *command_line, const char *option) {
    if (!command_line || !option || !option[0]) return 0;
    size_t option_length = 0u;
    while (option[option_length]) {
        if (is_space(option[option_length])) return 0;
        ++option_length;
    }

    const char *cursor = command_line;
    while (*cursor) {
        while (*cursor && is_space(*cursor)) ++cursor;
        const char *start = cursor;
        while (*cursor && !is_space(*cursor)) ++cursor;
        size_t length = (size_t)(cursor - start);
        if (length != option_length) continue;
        size_t i = 0u;
        while (i < length && start[i] == option[i]) ++i;
        if (i == length) return 1;
    }
    return 0;
}
