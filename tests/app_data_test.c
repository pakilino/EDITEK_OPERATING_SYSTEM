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

    assert(editek_app_file_delete("hello", "note.txt"));
    assert(!editek_app_file_read("hello", "note.txt", readback,
                                 sizeof(readback), &bytes_read));
    return 0;
}
