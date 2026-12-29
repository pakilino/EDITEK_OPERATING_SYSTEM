#include "cpu.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void boot_diag(const char *message) { (void)message; }

int main(void) {
    assert(!editek_cpu_detect(0));
    editek_cpu_info_t info;
    assert(editek_cpu_detect(&info));
    assert(info.vendor[0] != '\0');
    assert(strlen(info.vendor) == 12);
    assert(info.max_basic_leaf >= 1);
    assert(info.has_long_mode);
    assert(info.physical_address_bits == 0 || info.physical_address_bits >= 32);
    assert(info.virtual_address_bits == 0 || info.virtual_address_bits >= 32);
    printf("EDITEK CPU TEST: PASS (%s, family %u, model %u)\n",
           info.vendor, info.family, info.model);
    return 0;
}
