#ifndef EDITEK_BOOT_MODE_H
#define EDITEK_BOOT_MODE_H

#include <stddef.h>

typedef enum {
    EDITEK_BOOT_MODE_LIVE = 0,
    EDITEK_BOOT_MODE_STORAGE_SETUP = 1
} editek_boot_mode_t;

/* Parse exact command-line tokens; unknown options safely select live mode. */
static inline editek_boot_mode_t editek_boot_mode_parse(const char *cmdline) {
    static const char option[] = "editek.mode=storage-setup";
    if (!cmdline) return EDITEK_BOOT_MODE_LIVE;
    while (*cmdline) {
        while (*cmdline == ' ' || *cmdline == '\t') ++cmdline;
        const char *start = cmdline;
        while (*cmdline && *cmdline != ' ' && *cmdline != '\t') ++cmdline;
        size_t length = (size_t)(cmdline - start);
        if (length == sizeof(option) - 1u) {
            size_t i = 0;
            while (i < length && start[i] == option[i]) ++i;
            if (i == length) return EDITEK_BOOT_MODE_STORAGE_SETUP;
        }
    }
    return EDITEK_BOOT_MODE_LIVE;
}

#endif
