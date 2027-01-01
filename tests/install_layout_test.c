#include "install_layout.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void test_layout_boundaries(void) {
    editek_install_layout_t layout;
    const uint64_t minimum =
        EDITEK_INSTALL_ALIGNMENT_SECTORS +
        EDITEK_INSTALL_ESP_SECTORS +
        EDITEK_INSTALL_MIN_SYSTEM_SECTORS + 33u;
    memset(&layout, 0xA5, sizeof(layout));
    assert(!editek_install_layout_plan(minimum - 1u, &layout));
    for (size_t i = 0; i < sizeof(layout); ++i)
        assert(((const uint8_t *)&layout)[i] == 0xA5u);

    assert(editek_install_layout_plan(minimum, &layout));
    assert(layout.disk_sector_count == minimum);
    assert(layout.first_usable_lba == 34u);
    assert(layout.last_usable_lba == minimum - 34u);
    assert(layout.esp_start_lba == 2048u);
    assert(layout.esp_sector_count == 1048576u);
    assert(layout.system_start_lba == 1050624u);
    assert(layout.system_sector_count == 131072u);
}

static void test_alignment_and_bounds(void) {
    editek_install_layout_t layout;
    assert(editek_install_layout_plan(4u * 1024u * 1024u, &layout));
    assert(layout.esp_start_lba % EDITEK_INSTALL_ALIGNMENT_SECTORS == 0u);
    assert(layout.system_start_lba % EDITEK_INSTALL_ALIGNMENT_SECTORS == 0u);
    assert(layout.esp_start_lba + layout.esp_sector_count ==
           layout.system_start_lba);
    assert(layout.system_start_lba > layout.esp_start_lba);
    assert(layout.system_sector_count >= EDITEK_INSTALL_MIN_SYSTEM_SECTORS);
    assert(layout.system_start_lba + layout.system_sector_count - 1u ==
           layout.last_usable_lba);
    assert(layout.last_usable_lba < layout.disk_sector_count - 1u);
}

static void test_invalid_arguments(void) {
    editek_install_layout_t layout;
    assert(!editek_install_layout_plan(0u, &layout));
    assert(!editek_install_layout_plan(1u, &layout));
    assert(!editek_install_layout_plan(34u, &layout));
    assert(!editek_install_layout_plan(UINT64_MAX, 0));
}

static void test_type_guids(void) {
    static const uint8_t esp[16] = {
        0x28u,0x73u,0x2Au,0xC1u,0x1Fu,0xF8u,0xD2u,0x11u,
        0xBAu,0x4Bu,0x00u,0xA0u,0xC9u,0x3Eu,0xC9u,0x3Bu
    };
    assert(memcmp(editek_install_esp_type_guid, esp, sizeof(esp)) == 0);
    assert(memcmp(editek_install_esp_type_guid,
                  editek_install_system_type_guid, 16u) != 0);
}

int main(void) {
    test_layout_boundaries();
    test_alignment_and_bounds();
    test_invalid_arguments();
    test_type_guids();
    puts("EDITEK INSTALL LAYOUT PLANNER TEST: PASS");
    return 0;
}
