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
