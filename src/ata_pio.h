#ifndef EDITEK_ATA_PIO_H
#define EDITEK_ATA_PIO_H

#include "blockdev.h"

#define ATA_PIO_MAX_DEVICES 4
#define ATA_PIO_LBA28_SECTOR_LIMIT 0x10000000ULL
#define ATA_PIO_LBA48_SECTOR_LIMIT 0x0001000000000000ULL

/* Status 0x00 and 0xFF indicate an absent/floating ATA device. A completed
   command must also have BSY and DRQ clear and no ERR/DF bits set. */
static inline int ata_pio_status_valid(uint8_t status) {
    return status != 0u && status != 0xFFu;
}

static inline int ata_pio_status_idle(uint8_t status) {
    return ata_pio_status_valid(status) &&
           !(status & (0x01u | 0x08u | 0x20u | 0x80u));
}

/* Validate a transfer against device capacity and LBA28 addressability. */
static inline int ata_pio_lba28_range_valid(uint64_t lba, uint32_t count,
                                            uint64_t sector_count) {
    return count && lba < sector_count && lba < ATA_PIO_LBA28_SECTOR_LIMIT &&
           (uint64_t)count <= sector_count - lba &&
           (uint64_t)count <= ATA_PIO_LBA28_SECTOR_LIMIT - lba;
}

static inline int ata_pio_lba48_range_valid(uint64_t lba, uint32_t count,
                                            uint64_t sector_count) {
    return count && lba < sector_count &&
           lba < ATA_PIO_LBA48_SECTOR_LIMIT &&
           (uint64_t)count <= sector_count - lba &&
           (uint64_t)count <= ATA_PIO_LBA48_SECTOR_LIMIT - lba;
}

/* Return true only when IDENTIFY describes 512-byte logical sectors.
   If word 106 is invalid or does not advertise an extended logical size,
   ATA's legacy 256-word (512-byte) sector size applies. */
static inline int ata_pio_identify_512byte_sectors_valid(uint16_t word106,
                                                          uint16_t word117,
                                                          uint16_t word118) {
    if ((word106 & 0xC000u) == 0x4000u && (word106 & (1u << 12))) {
        uint32_t logical_sector_words = (uint32_t)word117 |
                                        ((uint32_t)word118 << 16);
        return logical_sector_words == 256u;
    }
    return 1;
}

/* Word 83 command-set bits are valid only when bits 15:14 are 01. */
static inline int ata_pio_identify_lba48_supported(uint16_t word83) {
    return (word83 & 0xC000u) == 0x4000u &&
           (word83 & (1u << 10)) != 0u;
}

/* IDENTIFY word 83 must be valid before its flush capability bits are used. */
static inline int ata_pio_identify_flush_ext_supported(uint16_t word83,
                                                        int lba48) {
    return lba48 && (word83 & 0xC000u) == 0x4000u &&
           (word83 & (1u << 13)) != 0u;
}

static inline int ata_pio_identify_flush_supported(uint16_t word83,
                                                    int lba48) {
    return (word83 & 0xC000u) == 0x4000u &&
           ((word83 & (1u << 12)) != 0u ||
            ata_pio_identify_flush_ext_supported(word83, lba48));
}

/* If enabled-state validity is absent, conservatively assume a supported
   write cache may be active and require an explicit flush command. */
static inline int ata_pio_identify_write_cache_may_be_enabled(
    uint16_t word83, uint16_t word82, uint16_t word85, uint16_t word87) {
    /* Word 83 validity gates words 82-84. Without it, the cache-support
       bit cannot prove that write caching is absent. */
    if ((word83 & 0xC000u) != 0x4000u) return 1;
    if (!(word82 & (1u << 5))) return 0;
    /* Word 87 validity gates the enabled-state bit in word 85. */
    if ((word87 & 0xC000u) != 0x4000u) return 1;
    return (word85 & (1u << 5)) != 0u;
}

static inline uint64_t ata_pio_identify_lba48_sector_count(
    uint16_t word100, uint16_t word101,
    uint16_t word102, uint16_t word103) {
    return (uint64_t)word100 | ((uint64_t)word101 << 16) |
           ((uint64_t)word102 << 32) | ((uint64_t)word103 << 48);
}

/* IDENTIFY LBA48 capacity is a sector count, so 2^48 is the maximum
   valid value; larger values indicate malformed/reserved high bits. */
static inline int ata_pio_identify_lba48_capacity_valid(uint64_t sectors) {
    return sectors != 0u && sectors <= ATA_PIO_LBA48_SECTOR_LIMIT;
}

/* ATA IDENTIFY strings store the first character in the high byte of each word. */
static inline void ata_pio_identify_string(const uint16_t *words,
                                            size_t word_count,
                                            char *out, size_t capacity) {
    if (!out || !capacity) return;
    size_t position = 0;
    if (words) {
        for (size_t i = 0; i < word_count; ++i) {
            uint8_t pair[2] = {(uint8_t)(words[i] >> 8), (uint8_t)words[i]};
            for (size_t j = 0; j < 2; ++j) {
                if (position + 1u >= capacity) break;
                uint8_t ch = pair[j];
                if (ch < 0x20u || ch > 0x7Eu) ch = '?';
                out[position++] = (char)ch;
            }
            if (position + 1u >= capacity) break;
        }
    }
    while (position && out[position - 1u] == ' ') --position;
    out[position] = 0;
}

/* Return the decoded model for a device registered by ata_pio_init. */
const char *ata_pio_model(const block_device_t *device);

/* A possibly active write cache requires a supported cache-flush command. */
static inline int ata_pio_write_persistence_supported(int flush_supported,
                                                       int cache_may_be_enabled) {
    return flush_supported || !cache_may_be_enabled;
}

/* Probe legacy ATA PIO channels and register LBA28/LBA48 disks. */
/* Mask bit 0 enables primary; bit 1 enables secondary compatibility mode. */
size_t ata_pio_init(block_device_t *devices, size_t capacity, uint8_t channel_mask);

#endif
