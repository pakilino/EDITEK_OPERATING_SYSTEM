#ifndef EDITEK_AHCI_DMA_H
#define EDITEK_AHCI_DMA_H

#include <stddef.h>
#include <stdint.h>
#include "ahci.h"

#define EDI_AHCI_DMA_PAGE_SIZE 4096u
#define EDI_AHCI_PRDT_ENTRIES_PER_TABLE 8u
#define EDI_AHCI_DMA_ADDRESS_LIMIT_32 0x100000000ull
#define EDI_AHCI_DMA_ADDRESS_LIMIT_64 (64ull * 1024ull * 1024ull * 1024ull)

typedef struct __attribute__((packed, aligned(32))) {
    uint16_t flags;
    uint16_t prdt_length;
    uint32_t transferred_bytes;
    uint32_t command_table_base;
    uint32_t command_table_base_upper;
    uint32_t reserved[4];
} editek_ahci_command_header_t;

typedef struct __attribute__((packed)) {
    uint32_t data_base;
    uint32_t data_base_upper;
    uint32_t reserved;
    uint32_t byte_count_and_interrupt;
} editek_ahci_prd_t;

typedef struct __attribute__((packed, aligned(128))) {
    uint8_t command_fis[64];
    uint8_t atapi_command[16];
    uint8_t reserved[48];
    editek_ahci_prd_t prdt[EDI_AHCI_PRDT_ENTRIES_PER_TABLE];
} editek_ahci_command_table_t;

_Static_assert(sizeof(editek_ahci_command_header_t) == 32u,
               "AHCI command header must be 32 bytes");
_Static_assert(sizeof(editek_ahci_prd_t) == 16u,
               "AHCI PRD entry must be 16 bytes");
_Static_assert(sizeof(editek_ahci_command_table_t) == 256u,
               "AHCI command table must be 256 bytes");
_Static_assert(_Alignof(editek_ahci_command_table_t) == 128u,
               "AHCI command table must be 128-byte aligned");

typedef uint64_t (*editek_ahci_dma_alloc_fn)(void *context,
                                             size_t page_count,
                                             uint64_t max_address);
typedef int (*editek_ahci_dma_free_fn)(void *context,
                                       uint64_t physical_address,
                                       size_t page_count);
typedef void *(*editek_ahci_dma_phys_to_virt_fn)(void *context,
                                                  uint64_t physical_address);

typedef struct {
    void *context;
    editek_ahci_dma_alloc_fn alloc_pages;
    editek_ahci_dma_free_fn free_pages;
    editek_ahci_dma_phys_to_virt_fn phys_to_virt;
} editek_ahci_dma_allocator_t;

typedef struct {
    uint64_t command_list_physical;
    uint64_t received_fis_physical;
    uint64_t command_tables_physical;
    uint64_t data_buffer_physical;
    void *command_list;
    void *received_fis;
    editek_ahci_command_table_t *command_tables;
    void *data_buffer;
    size_t command_table_pages;
    unsigned command_slots;
    uint64_t dma_address_limit;
} editek_ahci_port_dma_resources_t;

/* Allocate and zero DMA structures without programming HBA registers.
   All allocations are physically contiguous and stay within the HBA's
   advertised DMA address width. PCI bus mastering remains disabled. */
int editek_ahci_port_dma_prepare(
    editek_ahci_port_dma_resources_t *resources, uint32_t hba_capabilities,
    const editek_ahci_dma_allocator_t *allocator);

/* Release all prepared buffers. Returns false if any allocator release fails. */
int editek_ahci_port_dma_release(
    editek_ahci_port_dma_resources_t *resources,
    const editek_ahci_dma_allocator_t *allocator);

#endif
