#ifndef EDITEK_EXECUTABLE_FORMAT_H
#define EDITEK_EXECUTABLE_FORMAT_H

#include <stdint.h>

#define EDI_EXECUTABLE_MAGIC "EDITEKX1"
#define EDI_EXECUTABLE_VERSION 1u
#define EDI_EXECUTABLE_ARCH_X86_64 0x8664u
#define EDI_EXECUTABLE_MAX_SEGMENTS 16u
#define EDI_EXECUTABLE_FLAG_EXEC 0x1u
#define EDI_EXECUTABLE_FLAG_WRITE 0x2u
#define EDI_EXECUTABLE_FLAG_READ 0x4u
#define EDI_EXECUTABLE_PAGE_SIZE 4096u

typedef struct __attribute__((packed)) {
    uint8_t magic[8];
    uint32_t version;
    uint32_t architecture;
    uint32_t header_size;
    uint32_t segment_count;
    uint64_t entry;
    uint64_t image_size;
    uint64_t segment_table_offset;
    uint64_t payload_offset;
    uint64_t checksum;
} editek_executable_header_t;

typedef struct __attribute__((packed)) {
    uint64_t virtual_address;
    uint64_t file_offset;
    uint64_t file_size;
    uint64_t memory_size;
    uint32_t flags;
    uint32_t alignment;
} editek_executable_segment_t;

_Static_assert(sizeof(editek_executable_header_t) == 64u,
               "EDITEK executable header ABI");
_Static_assert(sizeof(editek_executable_segment_t) == 40u,
               "EDITEK executable segment ABI");

#endif
