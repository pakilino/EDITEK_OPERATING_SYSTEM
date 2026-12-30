#include "ata_identify.h"

int editek_parse_ata_identify(const uint16_t words[256],
                              uint64_t *sector_count, int *supports_lba48) {
    if (!words || !sector_count || !supports_lba48) return 0;
    if (!(words[49] & (1u << 9))) return 0;

    /* The kernel block-device ABI currently uses 512-byte logical sectors.
       Word 106 is valid only when bits 15:14 are 01; bit 12 then indicates
       that each logical sector is larger than 256 words (512 bytes). */
    uint16_t sector_info = words[106];
    if ((sector_info & 0xC000u) == 0x4000u &&
        (sector_info & (1u << 12))) return 0;

    uint64_t sectors28 = (uint32_t)words[60] |
                         ((uint64_t)words[61] << 16);
    uint16_t command_sets = words[83];
    int lba48_valid = (command_sets & 0xC000u) == 0x4000u &&
                      (command_sets & (1u << 10));
    uint64_t sectors48 = (uint64_t)words[100] |
                         ((uint64_t)words[101] << 16) |
                         ((uint64_t)words[102] << 32) |
                         ((uint64_t)words[103] << 48);

    if (lba48_valid && sectors48 && sectors48 <= (1ULL << 48)) {
        *sector_count = sectors48;
        *supports_lba48 = 1;
        return 1;
    }
    if (!sectors28 || sectors28 > 0x10000000ULL) return 0;
    *sector_count = sectors28;
    *supports_lba48 = 0;
    return 1;
}

int editek_ata_identify_supports_dma(const uint16_t words[256]) {
    return words && (words[49] & (1u << 8));
}
