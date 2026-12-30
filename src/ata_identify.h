#ifndef EDITEK_ATA_IDENTIFY_H
#define EDITEK_ATA_IDENTIFY_H

#include <stdint.h>

/* Parse a 512-byte logical-sector ATA IDENTIFY DEVICE block. */
int editek_parse_ata_identify(const uint16_t words[256],
                              uint64_t *sector_count, int *supports_lba48);
int editek_ata_identify_supports_dma(const uint16_t words[256]);

#endif
