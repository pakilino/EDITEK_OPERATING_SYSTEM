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
    if (!resources || !allocator || !allocator->free_pages ||
        resources->command_active)
        return 0;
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

    /* Stopping ST/CR and FRE/FR does not by itself prove that the HBA has
       relinquished command-list or queued-command DMA ownership. Keep the
       port unavailable while either hardware activity bitmap is nonzero. */
    uint32_t command_issue = ops->read32(ops->context, port,
                                         EDI_AHCI_PORT_REG_CI);
    uint32_t sata_active = ops->read32(ops->context, port,
                                       EDI_AHCI_PORT_REG_SACT);
    if (command_issue == UINT32_MAX || sata_active == UINT32_MAX)
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (command_issue || sata_active)
        return EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_ACTIVE;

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
        port >= 32u || !poll_limit || resources->command_active ||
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

    /* Do not replace CLB/FB while the controller still reports outstanding
       commands. This guard also protects callers that do not first invoke
       editek_ahci_port_quiesce(). */
    uint32_t command_issue = ops->read32(ops->context, port,
                                         EDI_AHCI_PORT_REG_CI);
    uint32_t sata_active = ops->read32(ops->context, port,
                                       EDI_AHCI_PORT_REG_SACT);
    if (command_issue == UINT32_MAX || sata_active == UINT32_MAX)
        return EDI_AHCI_PORT_DMA_PROGRAM_INVALID;
    if (command_issue || sata_active)
        return EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_ACTIVE;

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


editek_ahci_identify_status_t editek_ahci_identify_device(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    editek_ahci_port_dma_resources_t *resources, uint32_t poll_limit) {
    if (!ops || !ops->read32 || !ops->write32 || !resources ||
        port >= 32u || !poll_limit || resources->command_active ||
        !resources->command_list || !resources->received_fis ||
        !resources->command_tables || !resources->data_buffer ||
        !resources->command_slots || !resources->command_table_pages ||
        !dma_region_valid(resources->command_list_physical,
                          EDI_AHCI_DMA_PAGE_SIZE,
                          resources->dma_address_limit) ||
        !dma_region_valid(resources->command_tables_physical,
                          sizeof(editek_ahci_command_table_t),
                          resources->dma_address_limit) ||
        !dma_region_valid(resources->data_buffer_physical, 512u,
                          resources->dma_address_limit) ||
        ((uintptr_t)resources->command_list & 1023u) ||
        ((uintptr_t)resources->command_tables & 127u))
        return EDI_AHCI_IDENTIFY_INVALID;

    uint32_t command = ops->read32(ops->context, port,
                                   EDI_AHCI_PORT_REG_CMD);
    if (command == UINT32_MAX ||
        (command & (EDI_AHCI_PXCMD_FRE | EDI_AHCI_PXCMD_FR)) !=
        (EDI_AHCI_PXCMD_FRE | EDI_AHCI_PXCMD_FR))
        return EDI_AHCI_IDENTIFY_INVALID;

    if (!(command & EDI_AHCI_PXCMD_ST)) {
        if (command & EDI_AHCI_PXCMD_CR)
            return EDI_AHCI_IDENTIFY_INVALID;
        if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CMD,
                          command | EDI_AHCI_PXCMD_ST))
            return EDI_AHCI_IDENTIFY_WRITE_FAILED;
        int started = 0;
        for (uint32_t i = 0; i < poll_limit; ++i) {
            command = ops->read32(ops->context, port,
                                  EDI_AHCI_PORT_REG_CMD);
            if (command == UINT32_MAX)
                return EDI_AHCI_IDENTIFY_INVALID;
            if (command & EDI_AHCI_PXCMD_CR) {
                started = 1;
                break;
            }
            if (ops->relax) ops->relax(ops->context);
        }
        if (!started) return EDI_AHCI_IDENTIFY_ENGINE_START_TIMEOUT;
    }

    int ready = 0;
    for (uint32_t i = 0; i < poll_limit; ++i) {
        uint32_t tfd = ops->read32(ops->context, port,
                                   EDI_AHCI_PORT_REG_TFD);
        if (tfd == UINT32_MAX) return EDI_AHCI_IDENTIFY_INVALID;
        if (!(tfd & (EDI_AHCI_PXTFD_BSY | EDI_AHCI_PXTFD_DRQ))) {
            ready = 1;
            break;
        }
        if (ops->relax) ops->relax(ops->context);
    }
    if (!ready) return EDI_AHCI_IDENTIFY_DEVICE_BUSY_TIMEOUT;

    uint32_t ci = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CI);
    uint32_t sact = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_SACT);
    if (ci == UINT32_MAX || sact == UINT32_MAX)
        return EDI_AHCI_IDENTIFY_INVALID;
    if ((ci | sact) & 1u) return EDI_AHCI_IDENTIFY_SLOT_BUSY;

    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_IS, UINT32_MAX) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_SERR, UINT32_MAX))
        return EDI_AHCI_IDENTIFY_WRITE_FAILED;

    editek_ahci_command_header_t *headers =
        (editek_ahci_command_header_t *)resources->command_list;
    editek_ahci_command_table_t *table = &resources->command_tables[0];
    zero_bytes(&headers[0], sizeof(headers[0]));
    zero_bytes(table, sizeof(*table));
    headers[0].flags = 5u; /* Register H2D FIS, 5 DWORDs, device-to-host. */
    headers[0].prdt_length = 1u;
    headers[0].command_table_base =
        (uint32_t)resources->command_tables_physical;
    headers[0].command_table_base_upper =
        (uint32_t)(resources->command_tables_physical >> 32);
    table->command_fis[0] = 0x27u; /* Register host-to-device FIS. */
    table->command_fis[1] = 0x80u; /* Command bit. */
    table->command_fis[2] = 0xecu; /* IDENTIFY DEVICE. */
    table->prdt[0].data_base = (uint32_t)resources->data_buffer_physical;
    table->prdt[0].data_base_upper =
        (uint32_t)(resources->data_buffer_physical >> 32);
    table->prdt[0].byte_count_and_interrupt = 511u; /* 512 bytes - 1. */
    zero_bytes(resources->data_buffer, 512u);

    __sync_synchronize();
    /* A failed MMIO write can still have reached the controller. Retain
       every DMA region unless slot zero is later observed inactive. */
    resources->command_active = 1u;
    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CI, 1u))
        return EDI_AHCI_IDENTIFY_WRITE_FAILED;

    int completed = 0;
    for (uint32_t i = 0; i < poll_limit; ++i) {
        uint32_t interrupt_status = ops->read32(
            ops->context, port, EDI_AHCI_PORT_REG_IS);
        ci = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CI);
        if (interrupt_status == UINT32_MAX || ci == UINT32_MAX)
            return EDI_AHCI_IDENTIFY_INVALID;
        if (!(ci & 1u)) resources->command_active = 0u;
        if (interrupt_status & EDI_AHCI_PXIS_TFES)
            return EDI_AHCI_IDENTIFY_DEVICE_ERROR;
        if (!(ci & 1u)) {
            completed = 1;
            break;
        }
        if (ops->relax) ops->relax(ops->context);
    }
    if (!completed) return EDI_AHCI_IDENTIFY_COMMAND_TIMEOUT;

    uint32_t interrupt_status = ops->read32(
        ops->context, port, EDI_AHCI_PORT_REG_IS);
    uint32_t tfd = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_TFD);
    if (interrupt_status == UINT32_MAX || tfd == UINT32_MAX)
        return EDI_AHCI_IDENTIFY_INVALID;
    if ((interrupt_status & EDI_AHCI_PXIS_TFES) ||
        (tfd & (EDI_AHCI_PXTFD_ERR | EDI_AHCI_PXTFD_DF)))
        return EDI_AHCI_IDENTIFY_DEVICE_ERROR;
    if (headers[0].transferred_bytes != 512u)
        return EDI_AHCI_IDENTIFY_SHORT_TRANSFER;
    return EDI_AHCI_IDENTIFY_OK;
}

int editek_ahci_identify_sector_count(const uint16_t identify_words[256],
                                      uint64_t *sector_count) {
    if (!identify_words || !sector_count) return 0;
    uint64_t sectors = 0;
    uint16_t command_set_2 = identify_words[83];
    if ((command_set_2 & 0xc000u) == 0x4000u &&
        (command_set_2 & (1u << 10))) {
        sectors = (uint64_t)identify_words[100] |
                  ((uint64_t)identify_words[101] << 16) |
                  ((uint64_t)identify_words[102] << 32) |
                  ((uint64_t)identify_words[103] << 48);
    }
    if (!sectors && (identify_words[49] & (1u << 9))) {
        sectors = (uint64_t)identify_words[60] |
                  ((uint64_t)identify_words[61] << 16);
    }
    if (!sectors) return 0;
    *sector_count = sectors;
    return 1;
}


static editek_ahci_dma_command_status_t ahci_start_command_engine(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    uint32_t poll_limit) {
    uint32_t command = ops->read32(ops->context, port,
                                   EDI_AHCI_PORT_REG_CMD);
    if (command == UINT32_MAX ||
        (command & (EDI_AHCI_PXCMD_FRE | EDI_AHCI_PXCMD_FR)) !=
        (EDI_AHCI_PXCMD_FRE | EDI_AHCI_PXCMD_FR))
        return EDI_AHCI_DMA_COMMAND_INVALID;
    if (command & EDI_AHCI_PXCMD_ST) {
        return (command & EDI_AHCI_PXCMD_CR)
            ? EDI_AHCI_DMA_COMMAND_OK : EDI_AHCI_DMA_COMMAND_INVALID;
    }
    if (command & EDI_AHCI_PXCMD_CR)
        return EDI_AHCI_DMA_COMMAND_INVALID;
    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CMD,
                      command | EDI_AHCI_PXCMD_ST))
        return EDI_AHCI_DMA_COMMAND_WRITE_FAILED;
    for (uint32_t i = 0; i < poll_limit; ++i) {
        command = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CMD);
        if (command == UINT32_MAX)
            return EDI_AHCI_DMA_COMMAND_INVALID;
        if (command & EDI_AHCI_PXCMD_CR)
            return EDI_AHCI_DMA_COMMAND_OK;
        if (ops->relax) ops->relax(ops->context);
    }
    return EDI_AHCI_DMA_COMMAND_ENGINE_START_TIMEOUT;
}

static editek_ahci_dma_command_status_t ahci_wait_command_ready(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    uint32_t poll_limit) {
    for (uint32_t i = 0; i < poll_limit; ++i) {
        uint32_t tfd = ops->read32(ops->context, port,
                                   EDI_AHCI_PORT_REG_TFD);
        if (tfd == UINT32_MAX) return EDI_AHCI_DMA_COMMAND_INVALID;
        if (!(tfd & (EDI_AHCI_PXTFD_BSY | EDI_AHCI_PXTFD_DRQ)))
            return EDI_AHCI_DMA_COMMAND_OK;
        if (ops->relax) ops->relax(ops->context);
    }
    return EDI_AHCI_DMA_COMMAND_DEVICE_BUSY_TIMEOUT;
}

static editek_ahci_dma_command_status_t ahci_submit_dma_command(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    editek_ahci_port_dma_resources_t *resources, uint8_t command_code,
    uint64_t lba, uint16_t sectors, void *buffer, int write,
    int flush, uint32_t poll_limit) {
    if (!ops || !ops->read32 || !ops->write32 || !resources ||
        port >= 32u || !poll_limit || resources->command_active ||
        !resources->command_list || !resources->command_tables ||
        !resources->data_buffer || !resources->command_slots ||
        !resources->command_table_pages ||
        !dma_region_valid(resources->command_list_physical,
                          EDI_AHCI_DMA_PAGE_SIZE,
                          resources->dma_address_limit) ||
        !dma_region_valid(resources->command_tables_physical,
                          sizeof(editek_ahci_command_table_t),
                          resources->dma_address_limit) ||
        ((uintptr_t)resources->command_list & 1023u) ||
        ((uintptr_t)resources->command_tables & 127u))
        return EDI_AHCI_DMA_COMMAND_INVALID;

    uint32_t bytes = 0;
    if (flush) {
        if (buffer || sectors ||
            (command_code != EDI_AHCI_CMD_FLUSH_CACHE &&
             command_code != EDI_AHCI_CMD_FLUSH_CACHE_EXT))
            return EDI_AHCI_DMA_COMMAND_INVALID;
    } else {
        if (!buffer || !sectors ||
            sectors > EDI_AHCI_DMA_MAX_SECTORS_PER_COMMAND ||
            lba >= 0x0001000000000000ull ||
            (uint64_t)sectors > 0x0001000000000000ull - lba ||
            (command_code != EDI_AHCI_CMD_READ_DMA_EXT &&
             command_code != EDI_AHCI_CMD_WRITE_DMA_EXT) ||
            write != (command_code == EDI_AHCI_CMD_WRITE_DMA_EXT))
            return EDI_AHCI_DMA_COMMAND_INVALID;
        bytes = (uint32_t)sectors * 512u;
        if (!dma_region_valid(resources->data_buffer_physical, bytes,
                              resources->dma_address_limit))
            return EDI_AHCI_DMA_COMMAND_INVALID;
    }

    editek_ahci_dma_command_status_t status =
        ahci_start_command_engine(ops, port, poll_limit);
    if (status != EDI_AHCI_DMA_COMMAND_OK) return status;
    status = ahci_wait_command_ready(ops, port, poll_limit);
    if (status != EDI_AHCI_DMA_COMMAND_OK) return status;

    uint32_t ci = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CI);
    uint32_t sact = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_SACT);
    if (ci == UINT32_MAX || sact == UINT32_MAX)
        return EDI_AHCI_DMA_COMMAND_INVALID;
    if ((ci | sact) & 1u) return EDI_AHCI_DMA_COMMAND_SLOT_BUSY;

    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_IS, UINT32_MAX) ||
        !ops->write32(ops->context, port, EDI_AHCI_PORT_REG_SERR, UINT32_MAX))
        return EDI_AHCI_DMA_COMMAND_WRITE_FAILED;

    editek_ahci_command_header_t *headers =
        (editek_ahci_command_header_t *)resources->command_list;
    editek_ahci_command_table_t *table = &resources->command_tables[0];
    zero_bytes(&headers[0], sizeof(headers[0]));
    zero_bytes(table, sizeof(*table));
    headers[0].flags = (uint16_t)(5u | (write ? (1u << 6) : 0u));
    headers[0].prdt_length = flush ? 0u : 1u;
    headers[0].command_table_base =
        (uint32_t)resources->command_tables_physical;
    headers[0].command_table_base_upper =
        (uint32_t)(resources->command_tables_physical >> 32);
    table->command_fis[0] = 0x27u;
    table->command_fis[1] = 0x80u;
    table->command_fis[2] = command_code;
    if (!flush) {
        table->command_fis[4] = (uint8_t)lba;
        table->command_fis[5] = (uint8_t)(lba >> 8);
        table->command_fis[6] = (uint8_t)(lba >> 16);
        table->command_fis[7] = 0x40u; /* LBA mode. */
        table->command_fis[8] = (uint8_t)(lba >> 24);
        table->command_fis[9] = (uint8_t)(lba >> 32);
        table->command_fis[10] = (uint8_t)(lba >> 40);
        table->command_fis[12] = (uint8_t)sectors;
        table->command_fis[13] = (uint8_t)(sectors >> 8);
        table->prdt[0].data_base = (uint32_t)resources->data_buffer_physical;
        table->prdt[0].data_base_upper =
            (uint32_t)(resources->data_buffer_physical >> 32);
        table->prdt[0].byte_count_and_interrupt = bytes - 1u;
        if (write) {
            const uint8_t *source = (const uint8_t *)buffer;
            uint8_t *destination = (uint8_t *)resources->data_buffer;
            for (uint32_t i = 0; i < bytes; ++i)
                destination[i] = source[i];
        } else {
            zero_bytes(resources->data_buffer, bytes);
        }
    }

    __sync_synchronize();
    /* The doorbell write may reach hardware even if the MMIO accessor reports
       failure. Keep the DMA allocation pinned until CI confirms completion. */
    resources->command_active = 1u;
    if (!ops->write32(ops->context, port, EDI_AHCI_PORT_REG_CI, 1u))
        return EDI_AHCI_DMA_COMMAND_WRITE_FAILED;

    int completed = 0;
    for (uint32_t i = 0; i < poll_limit; ++i) {
        uint32_t interrupt_status = ops->read32(
            ops->context, port, EDI_AHCI_PORT_REG_IS);
        ci = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_CI);
        if (interrupt_status == UINT32_MAX || ci == UINT32_MAX)
            return EDI_AHCI_DMA_COMMAND_INVALID;
        if (!(ci & 1u)) resources->command_active = 0u;
        if (interrupt_status & EDI_AHCI_PXIS_TFES)
            return EDI_AHCI_DMA_COMMAND_DEVICE_ERROR;
        if (!(ci & 1u)) {
            completed = 1;
            break;
        }
        if (ops->relax) ops->relax(ops->context);
    }
    if (!completed) return EDI_AHCI_DMA_COMMAND_TIMEOUT;

    uint32_t interrupt_status = ops->read32(
        ops->context, port, EDI_AHCI_PORT_REG_IS);
    uint32_t tfd = ops->read32(ops->context, port, EDI_AHCI_PORT_REG_TFD);
    if (interrupt_status == UINT32_MAX || tfd == UINT32_MAX)
        return EDI_AHCI_DMA_COMMAND_INVALID;
    if ((interrupt_status & EDI_AHCI_PXIS_TFES) ||
        (tfd & (EDI_AHCI_PXTFD_ERR | EDI_AHCI_PXTFD_DF)))
        return EDI_AHCI_DMA_COMMAND_DEVICE_ERROR;
    if (!flush && headers[0].transferred_bytes != bytes)
        return EDI_AHCI_DMA_COMMAND_SHORT_TRANSFER;
    __sync_synchronize();
    if (!flush && !write) {
        const uint8_t *source = (const uint8_t *)resources->data_buffer;
        uint8_t *destination = (uint8_t *)buffer;
        for (uint32_t i = 0; i < bytes; ++i)
            destination[i] = source[i];
    }
    return EDI_AHCI_DMA_COMMAND_OK;
}

editek_ahci_dma_command_status_t editek_ahci_dma_read_write(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    editek_ahci_port_dma_resources_t *resources, uint64_t lba,
    uint32_t sector_count, void *buffer, int write, uint32_t poll_limit) {
    if (!sector_count || sector_count > UINT16_MAX)
        return EDI_AHCI_DMA_COMMAND_INVALID;
    return ahci_submit_dma_command(
        ops, port, resources,
        write ? EDI_AHCI_CMD_WRITE_DMA_EXT : EDI_AHCI_CMD_READ_DMA_EXT,
        lba, (uint16_t)sector_count, buffer, write != 0, 0, poll_limit);
}

editek_ahci_dma_command_status_t editek_ahci_dma_flush(
    const editek_ahci_port_mmio_ops_t *ops, unsigned port,
    editek_ahci_port_dma_resources_t *resources, uint8_t flush_command,
    uint32_t poll_limit) {
    return ahci_submit_dma_command(ops, port, resources, flush_command,
                                   0, 0, NULL, 0, 1, poll_limit);
}
