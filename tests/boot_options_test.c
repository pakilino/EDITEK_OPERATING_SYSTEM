#include "boot_options.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    assert(editek_cmdline_has_option("editek.safe=1", "editek.safe=1"));
    assert(editek_cmdline_has_option(
        "quiet   editek.safe=1\tdebug", "editek.safe=1"));
    assert(!editek_cmdline_has_option(
        "x-editek.safe=1", "editek.safe=1"));
    assert(!editek_cmdline_has_option(
        "editek.safe=10", "editek.safe=1"));
    assert(!editek_cmdline_has_option(
        "editek.safe=1x", "editek.safe=1"));
    assert(!editek_cmdline_has_option("", "editek.safe=1"));
    assert(!editek_cmdline_has_option("editek.safe=1", ""));
    assert(!editek_cmdline_has_option(0, "editek.safe=1"));
    assert(!editek_cmdline_has_option("editek.safe=1", 0));
    assert(!editek_cmdline_has_option("editek.safe=1", "bad option"));
    puts("EDITEK BOOT OPTIONS TEST: PASS");
    return 0;
}
