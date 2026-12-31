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

#define EDI_AHCI_PORT_REG_CLB  0x00u
#define EDI_AHCI_PORT_REG_CLBU 0x04u
#define EDI_AHCI_PORT_REG_FB   0x08u
#define EDI_AHCI_PORT_REG_FBU  0x0cu
#define EDI_AHCI_PORT_REG_IS   0x10u
#define EDI_AHCI_PORT_REG_IE   0x14u
#define EDI_AHCI_PORT_REG_CMD  0x18u
#define EDI_AHCI_PORT_REG_SERR 0x30u
#define EDI_AHCI_PXCMD_ST (1u << 0)
#define EDI_AHCI_PXCMD_FRE (1u << 4)
#define EDI_AHCI_PXCMD_FR (1u << 14)
#define EDI_AHCI_PXCMD_CR (1u << 15)

typedef uint32_t (*editek_ahci_port_read_fn)(void *context, unsigned port,
                                              uint32_t offset);
typedef int (*editek_ahci_port_write_fn)(void *context, unsigned port,
                                         uint32_t offset, uint32_t value);
typedef void (*editek_ahci_port_relax_fn)(void *context);
typedef struct {
    void *context;
    editek_ahci_port_read_fn read32;
    editek_ahci_port_write_fn write32;
    editek_ahci_port_relax_fn relax;
} editek_ahci_port_mmio_ops_t;

typedef enum {
    EDI_AHCI_PORT_DMA_PROGRAM_OK = 0,
    EDI_AHCI_PORT_DMA_PROGRAM_INVALID,
    EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_STOP_TIMEOUT,
    EDI_AHCI_PORT_DMA_PROGRAM_FIS_STOP_TIMEOUT,
    EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED
} editek_ahci_port_dma_program_status_t;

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

/* Quiesce any implemented port before enabling controller bus mastering. */
editek_ahci_port_dma_program_status_t editek_ahci_port_quiesce(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    uint32_t poll_limit);

/* Stop both port engines with bounded waits, then program CLB/FB.
   This does not enable PCI bus mastering or restart either engine. */
editek_ahci_port_dma_program_status_t editek_ahci_port_dma_program(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    const editek_ahci_port_dma_resources_t *resources,
    uint32_t poll_limit);

typedef enum {
    EDI_AHCI_FIS_ENGINE_OK = 0,
    EDI_AHCI_FIS_ENGINE_INVALID,
    EDI_AHCI_FIS_ENGINE_START_TIMEOUT,
    EDI_AHCI_FIS_ENGINE_STOP_TIMEOUT,
    EDI_AHCI_FIS_ENGINE_WRITE_FAILED
} editek_ahci_fis_engine_status_t;

/* Start/stop only the FIS receive engine. PxCMD.ST remains clear. */
editek_ahci_fis_engine_status_t editek_ahci_port_fis_start(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    uint32_t poll_limit);
editek_ahci_fis_engine_status_t editek_ahci_port_fis_stop(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    uint32_t poll_limit);

#endif
