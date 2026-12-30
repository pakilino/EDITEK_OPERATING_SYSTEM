#include "ata_identify.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void set_capacity28(uint16_t words[256], uint32_t sectors) {
    words[60] = (uint16_t)sectors;
    words[61] = (uint16_t)(sectors >> 16);
}

static void set_capacity48(uint16_t words[256], uint64_t sectors) {
    words[100] = (uint16_t)sectors;
    words[101] = (uint16_t)(sectors >> 16);
    words[102] = (uint16_t)(sectors >> 32);
    words[103] = (uint16_t)(sectors >> 48);
}

int main(void) {
    uint16_t words[256] = {0};
    uint64_t sectors = 0u;
    int lba48 = 0;

    words[49] = 1u << 9;
    assert(!editek_ata_identify_supports_dma(words));
    words[49] |= 1u << 8;
    assert(editek_ata_identify_supports_dma(words));
    words[83] = 0x4400u;
    set_capacity28(words, 0x0FFFFFFFu);
    set_capacity48(words, 0x123456789ABCu);
    assert(editek_parse_ata_identify(words, &sectors, &lba48));
    assert(lba48 == 1 && sectors == 0x123456789ABCu);

    memset(words, 0, sizeof(words));
    words[49] = 1u << 9;
    assert(!editek_ata_identify_supports_dma(words));
    set_capacity28(words, 0x0FFFFFFFu);
    assert(editek_parse_ata_identify(words, &sectors, &lba48));
    assert(lba48 == 0 && sectors == 0x0FFFFFFFu);

    /* 512e: physical sectors may be larger while logical sectors stay 512B. */
    words[106] = 0x6003u;
    assert(editek_parse_ata_identify(words, &sectors, &lba48));

    /* Native 4Kn logical sectors are rejected rather than misread as 512B. */
    words[106] = 0x5000u;
    assert(!editek_parse_ata_identify(words, &sectors, &lba48));

    memset(words, 0, sizeof(words));
    set_capacity28(words, 1000u);
    assert(!editek_parse_ata_identify(words, &sectors, &lba48));
    memset(words, 0, sizeof(words));
    words[49] = 1u << 9;
    assert(!editek_parse_ata_identify(words, &sectors, &lba48));
    set_capacity28(words, 0x10000001u);
    assert(!editek_parse_ata_identify(words, &sectors, &lba48));

    assert(!editek_parse_ata_identify(0, &sectors, &lba48));
    assert(!editek_parse_ata_identify(words, 0, &lba48));
    assert(!editek_parse_ata_identify(words, &sectors, 0));

    puts("EDITEK ATA IDENTIFY TEST: PASS");
    return 0;
}
