#include "ahci_dma.h"

static void zero_bytes(void *memory, size_t length) {
    uint8_t *bytes = (uint8_t *)memory;
    for (size_t i = 0; i < length; ++i) bytes[i] = 0;
}

static int allocate_region(const editek_ahci_dma_allocator_t *allocator,
                           size_t pages, uint64_t limit,
                           uint64_t *physical, void **virtual_address) {
    if (!allocator || !allocator->alloc_pages || !allocator->free_pages ||
        !allocator->phys_to_virt || !pages || !physical || !virtual_address ||
        (uint64_t)pages > UINT64_MAX / EDI_AHCI_DMA_PAGE_SIZE)
        return 0;

    uint64_t bytes = (uint64_t)pages * EDI_AHCI_DMA_PAGE_SIZE;
    uint64_t address = allocator->alloc_pages(allocator->context, pages, limit);
    if (!address) return 0;
    if ((address & (EDI_AHCI_DMA_PAGE_SIZE - 1u)) ||
        address >= limit || bytes > limit - address) {
        (void)allocator->free_pages(allocator->context, address, pages);
        return 0;
    }

    void *mapped = allocator->phys_to_virt(allocator->context, address);
    if (!mapped) {
        (void)allocator->free_pages(allocator->context, address, pages);
        return 0;
    }
    zero_bytes(mapped, (size_t)bytes);
    *physical = address;
    *virtual_address = mapped;
    return 1;
}

static void release_partial(editek_ahci_port_dma_resources_t *r,
                            const editek_ahci_dma_allocator_t *allocator) {
    if (r->data_buffer_physical)
        (void)allocator->free_pages(allocator->context,
                                    r->data_buffer_physical, 1u);
    if (r->command_tables_physical)
        (void)allocator->free_pages(allocator->context,
                                    r->command_tables_physical,
                                    r->command_table_pages);
    if (r->received_fis_physical)
        (void)allocator->free_pages(allocator->context,
                                    r->received_fis_physical, 1u);
    if (r->command_list_physical)
        (void)allocator->free_pages(allocator->context,
                                    r->command_list_physical, 1u);
}

int editek_ahci_port_dma_prepare(
    editek_ahci_port_dma_resources_t *resources, uint32_t hba_capabilities,
    const editek_ahci_dma_allocator_t *allocator) {
    if (!resources || !allocator || !allocator->alloc_pages ||
        !allocator->free_pages || !allocator->phys_to_virt ||
        hba_capabilities == UINT32_MAX)
        return 0;

    editek_ahci_port_dma_resources_t prepared = {0};
    prepared.command_slots = editek_ahci_cap_command_slots(hba_capabilities);
    prepared.dma_address_limit = editek_ahci_has_64bit_dma(hba_capabilities)
        ? EDI_AHCI_DMA_ADDRESS_LIMIT_64
        : EDI_AHCI_DMA_ADDRESS_LIMIT_32;
    uint64_t table_bytes =
        (uint64_t)prepared.command_slots * sizeof(editek_ahci_command_table_t);
    prepared.command_table_pages = (size_t)(
        (table_bytes + EDI_AHCI_DMA_PAGE_SIZE - 1u) /
        EDI_AHCI_DMA_PAGE_SIZE);
    if (!prepared.command_table_pages) return 0;

    if (!allocate_region(allocator, 1u, prepared.dma_address_limit,
                         &prepared.command_list_physical,
                         &prepared.command_list) ||
        !allocate_region(allocator, 1u, prepared.dma_address_limit,
                         &prepared.received_fis_physical,
                         &prepared.received_fis) ||
        !allocate_region(allocator, prepared.command_table_pages,
                         prepared.dma_address_limit,
                         &prepared.command_tables_physical,
                         (void **)&prepared.command_tables) ||
        !allocate_region(allocator, 1u, prepared.dma_address_limit,
                         &prepared.data_buffer_physical,
                         &prepared.data_buffer)) {
        release_partial(&prepared, allocator);
        return 0;
    }

    *resources = prepared;
    return 1;
}

int editek_ahci_port_dma_release(
    editek_ahci_port_dma_resources_t *resources,
    const editek_ahci_dma_allocator_t *allocator) {
    if (!resources || !allocator || !allocator->free_pages) return 0;
    int success = 1;

#define RELEASE_REGION(physical_field, virtual_field, pages) do { \
    if (resources->physical_field) { \
        if (allocator->free_pages(allocator->context, \
                resources->physical_field, (pages))) { \
            resources->physical_field = 0; \
            resources->virtual_field = 0; \
        } else { \
            success = 0; \
        } \
    } \
} while (0)

    RELEASE_REGION(data_buffer_physical, data_buffer, 1u);
    RELEASE_REGION(command_tables_physical, command_tables,
                   resources->command_table_pages);
    RELEASE_REGION(received_fis_physical, received_fis, 1u);
    RELEASE_REGION(command_list_physical, command_list, 1u);
#undef RELEASE_REGION

    if (success) {
        zero_bytes(resources, sizeof(*resources));
    } else {
        if (!resources->command_tables_physical)
            resources->command_table_pages = 0;
        if (!resources->command_list_physical &&
            !resources->received_fis_physical &&
            !resources->command_tables_physical &&
            !resources->data_buffer_physical)
            zero_bytes(resources, sizeof(*resources));
    }
    return success;
}


static int dma_region_valid(uint64_t physical, uint64_t bytes,
                            uint64_t limit) {
    return physical && !(physical & (EDI_AHCI_DMA_PAGE_SIZE - 1u)) &&
           physical < limit && bytes && bytes <= limit - physical;
}

static int wait_port_command_clear(const editek_ahci_port_mmio_ops_t *ops,
                                   unsigned port, uint32_t mask,
                                   uint32_t poll_limit) {
    for (uint32_t i = 0; i < poll_limit; ++i) {
        uint32_t command = ops->read32(ops->context, port,
                                       EDI_AHCI_PORT_REG_CMD);
        if (command == UINT32_MAX) return -1;
        if (!(command & mask)) return 1;
        if (ops->relax) ops->relax(ops->context);
    }
    return 0;
}

editek_ahci_port_dma_program_status_t editek_ahci_port_quiesce(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    uint32_t poll_limit) {
    if (!ops || !ops->read32 || !ops->write32 || port >= 32u ||
        !poll_limit)
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    uint32_t command = ops->read32(ops->context, port,
                                   EDI_AHCI_PORT_REG_CMD);
    if (command == UINT32_MAX)
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CMD,
                      command & ~EDI_AHCI_PXCMD_ST))
        return EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED;
    int stopped = wait_port_command_clear(ops, port, EDI_AHCI_PXCMD_CR,
                                          poll_limit);
    if (stopped < 0) return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (!stopped)
        return EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_STOP_TIMEOUT;

    command = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CMD);
    if (command == UINT32_MAX)
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CMD,
                      command & ~EDI_AHCI_PXCMD_FRE))
        return EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED;
    stopped = wait_port_command_clear(ops, port, EDI_AHCI_PXCMD_FR,
                                      poll_limit);
    if (stopped < 0) return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (!stopped)
        return EDI_AHCI_PORT_DMA_PROGRAM_FIS_STOP_TIMEOUT;

    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_IE, 0u) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_IS, UINT32_MAX) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_SERR, UINT32_MAX))
        return EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED;
    return EDI_AHCI_PORT_DMA_PROGRAM_OK;
}

editek_ahci_port_dma_program_status_t editek_ahci_port_dma_program(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    const editek_ahci_port_dma_resources_t *resources,
    uint32_t poll_limit) {
    if (!ops || !ops->read32 || !ops->write32 || !resources ||
        port >= 32u || !poll_limit ||
        !resources->command_list || !resources->received_fis ||
        !resources->command_tables || !resources->data_buffer ||
        !resources->command_slots || resources->command_slots > 32u ||
        !resources->command_table_pages ||
        (resources->dma_address_limit != EDI_AHCI_DMA_ADDRESS_LIMIT_32 &&
         resources->dma_address_limit != EDI_AHCI_DMA_ADDRESS_LIMIT_64))
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;

    uint64_t table_bytes =
        (uint64_t)resources->command_slots *
        sizeof(editek_ahci_command_table_t);
    uint64_t table_capacity =
        (uint64_t)resources->command_table_pages *
        EDI_AHCI_DMA_PAGE_SIZE;
    if (table_capacity < table_bytes ||
        !dma_region_valid(resources->command_list_physical,
                          EDI_AHCI_DMA_PAGE_SIZE,
                          resources->dma_address_limit) ||
        !dma_region_valid(resources->received_fis_physical,
                          EDI_AHCI_DMA_PAGE_SIZE,
                          resources->dma_address_limit) ||
        !dma_region_valid(resources->command_tables_physical,
                          table_capacity, resources->dma_address_limit) ||
        !dma_region_valid(resources->data_buffer_physical,
                          EDI_AHCI_DMA_PAGE_SIZE,
                          resources->dma_address_limit) ||
        ((uintptr_t)resources->command_tables & 127u))
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;

    uint32_t command = ops->read32(ops->context, port,
                                   EDI_AHCI_PORT_REG_CMD);
    if (command == UINT32_MAX)
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CMD,
                      command & ~EDI_AHCI_PXCMD_ST))
        return EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED;

    int stopped = wait_port_command_clear(ops, port, EDI_AHCI_PXCMD_CR,
                                          poll_limit);
    if (stopped < 0) return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (!stopped)
        return EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_STOP_TIMEOUT;

    command = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CMD);
    if (command == UINT32_MAX)
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CMD,
                      command & ~EDI_AHCI_PXCMD_FRE))
        return EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED;

    stopped = wait_port_command_clear(ops, port, EDI_AHCI_PXCMD_FR,
                                      poll_limit);
    if (stopped < 0) return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (!stopped)
        return EDI_AHCI_PORT_DMA_PROGRAM_FIS_STOP_TIMEOUT;

    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_IE, 0u) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_IS, UINT32_MAX) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_SERR, UINT32_MAX) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CLB,
                      (uint32_t)resources->command_list_physical) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CLBU,
                      (uint32_t)(resources->command_list_physical >> 32)) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_FB,
                      (uint32_t)resources->received_fis_physical) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_FBU,
                      (uint32_t)(resources->received_fis_physical >> 32)))
        return EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED;

    return EDI_AHCI_PORT_DMA_PROGRAM_OK;
}


editek_ahci_fis_engine_status_t editek_ahci_port_fis_start(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    uint32_t poll_limit) {
    if (!ops || !ops->read32 || !ops->write32 || port >= 32u ||
        !poll_limit)
        return EDI_AHCI_FIS_ENGINE_INVALID;
    uint32_t command = ops->read32(ops->context, port,
                                   EDI_AHCI_PORT_REG_CMD);
    if (command == UINT32_MAX ||
        (command & (EDI_AHCI_PXCMD_ST | EDI_AHCI_PXCMD_CR)))
        return EDI_AHCI_FIS_ENGINE_INVALID;
    if (!(command & EDI_AHCI_PXCMD_FRE) &&
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CMD,
                      command | EDI_AHCI_PXCMD_FRE))
        return EDI_AHCI_FIS_ENGINE_WRITE_FAILED;

    for (uint32_t i = 0; i < poll_limit; ++i) {
        command = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CMD);
        if (command == UINT32_MAX)
            return EDI_AHCI_FIS_ENGINE_INVALID;
        if (command & EDI_AHCI_PXCMD_FR)
            return EDI_AHCI_FIS_ENGINE_OK;
        if (ops->relax) ops->relax(ops->context);
    }
    return EDI_AHCI_FIS_ENGINE_START_TIMEOUT;
}

editek_ahci_fis_engine_status_t editek_ahci_port_fis_stop(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    uint32_t poll_limit) {
    if (!ops || !ops->read32 || !ops->write32 || port >= 32u ||
        !poll_limit)
        return EDI_AHCI_FIS_ENGINE_INVALID;
    uint32_t command = ops->read32(ops->context, port,
                                   EDI_AHCI_PORT_REG_CMD);
    if (command == UINT32_MAX)
        return EDI_AHCI_FIS_ENGINE_INVALID;
    if (!(command & EDI_AHCI_PXCMD_FRE) &&
        !(command & EDI_AHCI_PXCMD_FR))
        return EDI_AHCI_FIS_ENGINE_OK;
    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CMD,
                      command & ~EDI_AHCI_PXCMD_FRE))
        return EDI_AHCI_FIS_ENGINE_WRITE_FAILED;
    for (uint32_t i = 0; i < poll_limit; ++i) {
        command = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CMD);
        if (command == UINT32_MAX)
            return EDI_AHCI_FIS_ENGINE_INVALID;
        if (!(command & EDI_AHCI_PXCMD_FR))
            return EDI_AHCI_FIS_ENGINE_OK;
        if (ops->relax) ops->relax(ops->context);
    }
    return EDI_AHCI_FIS_ENGINE_STOP_TIMEOUT;
}
