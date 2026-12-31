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
#define EDI_AHCI_PORT_REG_TFD  0x20u
#define EDI_AHCI_PORT_REG_SACT 0x34u
#define EDI_AHCI_PORT_REG_CI   0x38u
#define EDI_AHCI_PORT_REG_SERR 0x30u
#define EDI_AHCI_PXIS_TFES (1u << 30)
#define EDI_AHCI_PXTFD_ERR (1u << 0)
#define EDI_AHCI_PXTFD_DF  (1u << 5)
#define EDI_AHCI_PXTFD_DRQ (1u << 3)
#define EDI_AHCI_PXTFD_BSY (1u << 7)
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
    EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED,
    EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_ACTIVE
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
    /* Set once a command doorbell may have been accepted; cleared only after
       hardware reports slot zero inactive. Prevents freeing controller-owned DMA. */
    uint8_t command_active;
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

#define EDI_AHCI_CMD_READ_DMA_EXT 0x25u
#define EDI_AHCI_CMD_WRITE_DMA_EXT 0x35u
#define EDI_AHCI_CMD_FLUSH_CACHE 0xe7u
#define EDI_AHCI_CMD_FLUSH_CACHE_EXT 0xeau
#define EDI_AHCI_DMA_MAX_SECTORS_PER_COMMAND 8u

typedef enum {
    EDI_AHCI_DMA_COMMAND_OK = 0,
    EDI_AHCI_DMA_COMMAND_INVALID,
    EDI_AHCI_DMA_COMMAND_ENGINE_START_TIMEOUT,
    EDI_AHCI_DMA_COMMAND_DEVICE_BUSY_TIMEOUT,
    EDI_AHCI_DMA_COMMAND_SLOT_BUSY,
    EDI_AHCI_DMA_COMMAND_WRITE_FAILED,
    EDI_AHCI_DMA_COMMAND_TIMEOUT,
    EDI_AHCI_DMA_COMMAND_DEVICE_ERROR,
    EDI_AHCI_DMA_COMMAND_SHORT_TRANSFER
} editek_ahci_dma_command_status_t;

/* Serialized LBA48 transfers use one 4 KiB bounce buffer (up to 8 sectors). */
editek_ahci_dma_command_status_t editek_ahci_dma_read_write(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    editek_ahci_port_dma_resources_t *resources, uint64_t lba,
    uint32_t sector_count, void *buffer, int write, uint32_t poll_limit);

/* Flush the device's write cache using FLUSH CACHE or FLUSH CACHE EXT. */
editek_ahci_dma_command_status_t editek_ahci_dma_flush(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    editek_ahci_port_dma_resources_t *resources, uint8_t flush_command,
    uint32_t poll_limit);

typedef enum {
    EDI_AHCI_IDENTIFY_OK = 0,
    EDI_AHCI_IDENTIFY_INVALID,
    EDI_AHCI_IDENTIFY_ENGINE_START_TIMEOUT,
    EDI_AHCI_IDENTIFY_DEVICE_BUSY_TIMEOUT,
    EDI_AHCI_IDENTIFY_SLOT_BUSY,
    EDI_AHCI_IDENTIFY_WRITE_FAILED,
    EDI_AHCI_IDENTIFY_COMMAND_TIMEOUT,
    EDI_AHCI_IDENTIFY_DEVICE_ERROR,
    EDI_AHCI_IDENTIFY_SHORT_TRANSFER
} editek_ahci_identify_status_t;

/* Issue ATA IDENTIFY DEVICE through command slot zero using one 512-byte PRD.
   Requires an active FIS receive engine and programmed DMA base registers. */
editek_ahci_identify_status_t editek_ahci_identify_device(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    editek_ahci_port_dma_resources_t *resources, uint32_t poll_limit);

/* Parse the reported logical sector count (LBA48 preferred, LBA28 fallback). */
int editek_ahci_identify_sector_count(const uint16_t identify_words[256],
                                      uint64_t *sector_count);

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
