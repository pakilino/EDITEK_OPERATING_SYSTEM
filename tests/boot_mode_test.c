#include "boot_mode.h"

#include <assert.h>

int main(void) {
    assert(editek_boot_mode_parse(0) == EDITEK_BOOT_MODE_LIVE);
    assert(editek_boot_mode_parse("") == EDITEK_BOOT_MODE_LIVE);
    assert(editek_boot_mode_parse("editek.mode=live") == EDITEK_BOOT_MODE_LIVE);
    assert(editek_boot_mode_parse("editek.mode=storage-setup") ==
           EDITEK_BOOT_MODE_STORAGE_SETUP);
    assert(editek_boot_mode_parse("quiet editek.mode=storage-setup") ==
           EDITEK_BOOT_MODE_STORAGE_SETUP);
    assert(editek_boot_mode_parse("\tquiet\teditek.mode=storage-setup\t") ==
           EDITEK_BOOT_MODE_STORAGE_SETUP);
    assert(editek_boot_mode_parse("x-editek.mode=storage-setup") ==
           EDITEK_BOOT_MODE_LIVE);
    assert(editek_boot_mode_parse("editek.mode=storage-setup-extra") ==
           EDITEK_BOOT_MODE_LIVE);
    assert(editek_boot_mode_parse("editek.mode=storage-setup=1") ==
           EDITEK_BOOT_MODE_LIVE);
    return 0;
}
