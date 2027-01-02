#ifndef EDITEK_PARTITION_PLAN_H
#define EDITEK_PARTITION_PLAN_H

#include <stddef.h>
#include <stdint.h>
#include "partition.h"

#define EDI_PARTITION_ALIGNMENT_SECTORS 2048u

typedef struct {
    uint64_t start_lba;
    uint64_t sector_count;
} edi_partition_extent_t;

/* Finds the first aligned free extent within GPT's usable LBA range.
   Existing entries are validated for overflow and overlap before planning. */
int edi_partition_find_free_extent(uint64_t first_usable_lba,
                                   uint64_t last_usable_lba,
                                   const mbr_partition_t *existing,
                                   size_t existing_count,
                                   uint64_t minimum_sectors,
                                   uint64_t alignment_sectors,
                                   edi_partition_extent_t *extent);

/* Validates that a proposed extent is wholly inside usable space and does not
   overlap any existing partition. This function performs no disk writes. */
int edi_partition_extent_is_available(uint64_t first_usable_lba,
                                      uint64_t last_usable_lba,
                                      const mbr_partition_t *existing,
                                      size_t existing_count,
                                      uint64_t start_lba,
                                      uint64_t sector_count);

#endif
