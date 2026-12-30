#include "app_data.h"
#include "vfs.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

void boot_diag(const char *message) { (void)message; }

int main(void) {
    vfs_init();
    assert(vfs_find_path("/") == vfs_root());
    assert(vfs_find_path("/HOME") < 0);

    assert(editek_app_data_root_ensure("hello"));
    assert(vfs_find_path("/HOME/hello") >= 0);
    assert(!editek_app_data_root_ensure("../other"));
    assert(!editek_app_data_root_ensure(""));

    static const char original[] = "private note";
    assert(editek_app_file_write("hello", "note.txt",
                                 original, sizeof(original) - 1u));
    char readback[32] = {0};
    size_t bytes_read = 0;
    assert(editek_app_file_read("hello", "note.txt", readback,
                                sizeof(readback), &bytes_read));
    assert(bytes_read == sizeof(original) - 1u);
    assert(memcmp(readback, original, bytes_read) == 0);

    assert(editek_app_data_root_ensure("other"));
    assert(vfs_find_path("/HOME/other") >= 0);
    bytes_read = 0;
    assert(!editek_app_file_read("other", "note.txt", readback,
                                 sizeof(readback), &bytes_read));
    assert(!editek_app_file_write("hello", "../other", original,
                                  sizeof(original) - 1u));
    assert(!editek_app_file_write("hello", "nested/file", original,
                                  sizeof(original) - 1u));
    assert(!editek_app_file_delete("hello", ".."));

    static const char replacement[] = "updated";
    assert(editek_app_file_write("hello", "note.txt",
                                 replacement, sizeof(replacement) - 1u));
    memset(readback, 0, sizeof(readback));
    bytes_read = 0;
    assert(editek_app_file_read("hello", "note.txt", readback,
                                sizeof(readback), &bytes_read));
    assert(bytes_read == sizeof(replacement) - 1u);
    assert(memcmp(readback, replacement, bytes_read) == 0);

    /* Absolute VFS lookup must reject malformed and traversing paths. */
    assert(vfs_find_path("HOME/hello") < 0);
    assert(vfs_find_path("/HOME//hello") < 0);
    assert(vfs_find_path("/HOME/../other") < 0);
    assert(vfs_find_path("/HOME/hello/") == vfs_find_path("/HOME/hello"));
    assert(vfs_find_path("/HOME/hello/note.txt") >= 0);
    assert(vfs_find_path("/HOME/hello/note.txt/child") < 0);

    /* Reads may be bounded to a smaller caller buffer. */
    char partial[4] = {0};
    size_t partial_bytes = 0;
    assert(editek_app_file_read("hello", "note.txt", partial,
                                sizeof(partial), &partial_bytes));
    assert(partial_bytes == sizeof(partial));
    assert(memcmp(partial, "upda", sizeof(partial)) == 0);

    assert(!editek_app_file_write("hello", "bad\\\\name", original,
                                  sizeof(original) - 1u));
    assert(!editek_app_file_write("hello", "abcdefghijklmnopqrstuvwxy",
                                  original, sizeof(original) - 1u));
    assert(editek_app_data_root_ensure("abcdefghijklmnopqrstuvwx"));
    assert(!editek_app_data_root_ensure("abcdefghijklmnopqrstuvwxy"));

    static const char settings[] = "theme=dark";
    assert(editek_app_file_write("hello", "prefs.ini",
                                 settings, sizeof(settings) - 1u));
    editek_app_file_entry_t entries[4];
    size_t entry_count = 0;
    assert(editek_app_file_list("hello", entries, 4u, &entry_count));
    assert(entry_count == 2u);
    assert(strcmp(entries[0].name, "note.txt") == 0);
    assert(entries[0].size == sizeof(replacement) - 1u);
    assert(strcmp(entries[1].name, "prefs.ini") == 0);
    assert(entries[1].size == sizeof(settings) - 1u);
    entry_count = 0;
    assert(!editek_app_file_list("hello", entries, 1u, &entry_count));
    assert(entry_count == 2u);
    assert(editek_app_file_list("other", entries, 4u, &entry_count));
    assert(entry_count == 0u);

    assert(editek_app_file_delete("hello", "prefs.ini"));
    assert(editek_app_file_delete("hello", "note.txt"));
    assert(!editek_app_file_read("hello", "note.txt", readback,
                                 sizeof(readback), &bytes_read));
    return 0;
}
