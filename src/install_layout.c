#include "install_layout.h"
#include <stddef.h>

const uint8_t editek_install_esp_type_guid[16] = {
    0x28u, 0x73u, 0x2Au, 0xC1u, 0x1Fu, 0xF8u, 0xD2u, 0x11u,
    0xBAu, 0x4Bu, 0x00u, 0xA0u, 0xC9u, 0x3Eu, 0xC9u, 0x3Bu
};

/* 7d454449-5445-4b4f-5345-445954454b01, encoded as GPT GUID bytes. */
const uint8_t editek_install_system_type_guid[16] = {
    0x49u, 0x44u, 0x45u, 0x7Du, 0x45u, 0x54u, 0x4Fu, 0x4Bu,
    0x53u, 0x45u, 0x44u, 0x59u, 0x54u, 0x45u, 0x4Bu, 0x01u
};

static int align_up(uint64_t value, uint64_t alignment, uint64_t *result) {
    uint64_t remainder;
    uint64_t add;
    if (!alignment || !result) return 0;
    remainder = value % alignment;
    add = remainder ? alignment - remainder : 0u;
    if (value > UINT64_MAX - add) return 0;
    *result = value + add;
    return 1;
}

int editek_install_layout_plan(uint64_t disk_sector_count,
                               editek_install_layout_t *layout) {
    editek_install_layout_t plan;
    uint64_t system_start;
    uint64_t last_usable;

    if (!layout || disk_sector_count < 2u) return 0;

    /* GPT reserves LBAs 0..33 at the front and 33 sectors at the end:
       128 entries * 128 bytes = 32 sectors, plus the backup header. */
    if (disk_sector_count <= 34u) return 0;
    last_usable = disk_sector_count - 34u;
    if (!align_up(EDITEK_INSTALL_ALIGNMENT_SECTORS +
                  EDITEK_INSTALL_ESP_SECTORS,
                  EDITEK_INSTALL_ALIGNMENT_SECTORS, &system_start))
        return 0;
    if (last_usable < system_start ||
        last_usable - system_start + 1u <
            EDITEK_INSTALL_MIN_SYSTEM_SECTORS)
        return 0;

    plan.disk_sector_count = disk_sector_count;
    plan.first_usable_lba = 34u;
    plan.last_usable_lba = last_usable;
    plan.esp_start_lba = EDITEK_INSTALL_ALIGNMENT_SECTORS;
    plan.esp_sector_count = EDITEK_INSTALL_ESP_SECTORS;
    plan.system_start_lba = system_start;
    plan.system_sector_count = last_usable - system_start + 1u;

    /* Keep the caller's output untouched on every failure path. */
    *layout = plan;
    return 1;
}
