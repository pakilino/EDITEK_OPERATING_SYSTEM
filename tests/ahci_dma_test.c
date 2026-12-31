#include "ahci_dma.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#define MOCK_PAGES 64u
typedef struct {
    uint8_t arena[MOCK_PAGES * EDI_AHCI_DMA_PAGE_SIZE] __attribute__((aligned(4096)));
    uint8_t used[MOCK_PAGES];
    uint64_t base;
    unsigned allocation_calls;
    unsigned fail_on_call;
    int fail_mapping;
} dma_mock_t;

static uint64_t mock_alloc(void *context, size_t pages, uint64_t limit) {
    dma_mock_t *m=context;
    ++m->allocation_calls;
    if (m->fail_on_call && m->allocation_calls==m->fail_on_call) return 0;
    for (unsigned first=0;first<MOCK_PAGES;first++) {
        if ((uint64_t)pages > MOCK_PAGES-first) break;
        uint64_t physical=m->base+(uint64_t)first*EDI_AHCI_DMA_PAGE_SIZE;
        uint64_t bytes=(uint64_t)pages*EDI_AHCI_DMA_PAGE_SIZE;
        if (physical>=limit || bytes>limit-physical) continue;
        size_t n=0;
        while (n<pages && !m->used[first+n]) ++n;
        if (n!=pages) { first+=(unsigned)n; continue; }
        for (n=0;n<pages;n++) m->used[first+n]=1;
        return physical;
    }
    return 0;
}
static int mock_free(void *context, uint64_t physical, size_t pages) {
    dma_mock_t *m=context;
    if (physical<m->base ||
        ((physical-m->base)&(EDI_AHCI_DMA_PAGE_SIZE-1u))) return 0;
    uint64_t first=(physical-m->base)/EDI_AHCI_DMA_PAGE_SIZE;
    if (first>=MOCK_PAGES || pages>MOCK_PAGES-first) return 0;
    for (size_t i=0;i<pages;i++) if (!m->used[first+i]) return 0;
    for (size_t i=0;i<pages;i++) m->used[first+i]=0;
    return 1;
}
static void *mock_phys_to_virt(void *context, uint64_t physical) {
    dma_mock_t *m=context;
    if (m->fail_mapping || physical<m->base ||
        ((physical-m->base)&(EDI_AHCI_DMA_PAGE_SIZE-1u))) return 0;
    uint64_t page=(physical-m->base)/EDI_AHCI_DMA_PAGE_SIZE;
    if (page>=MOCK_PAGES || !m->used[page]) return 0;
    return &m->arena[page*EDI_AHCI_DMA_PAGE_SIZE];
}
static int all_zero(const void *memory, size_t length) {
    const uint8_t *p=memory;
    for(size_t i=0;i<length;i++) if(p[i]) return 0;
    return 1;
}
static unsigned used_count(const dma_mock_t *m) {
    unsigned count=0;
    for(unsigned i=0;i<MOCK_PAGES;i++) count+=m->used[i]!=0;
    return count;
}

int main(void) {
    dma_mock_t mock={0};
    mock.base=0x100000u;
    editek_ahci_dma_allocator_t allocator={
        &mock,mock_alloc,mock_free,mock_phys_to_virt
    };
    editek_ahci_port_dma_resources_t resources={0};

    /* Without S64A every allocation must remain below 4 GiB. */
    assert(editek_ahci_port_dma_prepare(&resources,7u<<8,&allocator));
    assert(resources.command_slots==8u);
    assert(resources.command_table_pages==1u);
    assert(resources.dma_address_limit==EDI_AHCI_DMA_ADDRESS_LIMIT_32);
    assert(resources.command_list_physical<EDI_AHCI_DMA_ADDRESS_LIMIT_32);
    assert(resources.received_fis_physical<EDI_AHCI_DMA_ADDRESS_LIMIT_32);
    assert(resources.command_tables_physical<EDI_AHCI_DMA_ADDRESS_LIMIT_32);
    assert(resources.data_buffer_physical<EDI_AHCI_DMA_ADDRESS_LIMIT_32);
    assert(((uintptr_t)resources.command_tables&127u)==0);
    assert(all_zero(resources.command_list,EDI_AHCI_DMA_PAGE_SIZE));
    assert(all_zero(resources.received_fis,EDI_AHCI_DMA_PAGE_SIZE));
    assert(all_zero(resources.command_tables,EDI_AHCI_DMA_PAGE_SIZE));
    assert(all_zero(resources.data_buffer,EDI_AHCI_DMA_PAGE_SIZE));
    assert(used_count(&mock)==4u);
    assert(editek_ahci_port_dma_release(&resources,&allocator));
    assert(used_count(&mock)==0u);

    /* A 32-slot HBA with S64A needs a two-page command-table pool. */
    mock=(dma_mock_t){0};
    mock.base=0x100000000ull;
    allocator.context=&mock;
    assert(editek_ahci_port_dma_prepare(
        &resources,(31u<<8)|EDI_AHCI_CAP_S64A,&allocator));
    assert(resources.command_slots==32u);
    assert(resources.command_table_pages==2u);
    assert(resources.dma_address_limit==EDI_AHCI_DMA_ADDRESS_LIMIT_64);
    assert(resources.command_tables_physical>=0x100000000ull);
    assert(used_count(&mock)==5u);
    assert(editek_ahci_port_dma_release(&resources,&allocator));
    assert(used_count(&mock)==0u);

    /* Allocation failure midway must release all earlier reservations. */
    mock=(dma_mock_t){0};
    mock.base=0x200000u;
    mock.fail_on_call=3u;
    allocator.context=&mock;
    resources=(editek_ahci_port_dma_resources_t){0};
    assert(!editek_ahci_port_dma_prepare(&resources,0,&allocator));
    assert(used_count(&mock)==0u);
    assert(resources.command_list_physical==0u);

    /* Failed HHDM translation must also unwind the allocated page. */
    mock=(dma_mock_t){0};
    mock.base=0x300000u;
    mock.fail_mapping=1;
    allocator.context=&mock;
    assert(!editek_ahci_port_dma_prepare(&resources,0,&allocator));
    assert(used_count(&mock)==0u);

    assert(!editek_ahci_port_dma_prepare(&resources,UINT32_MAX,&allocator));
    puts("AHCI DMA resource allocation tests passed");
    return 0;
}
