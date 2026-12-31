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

typedef struct {
    uint32_t registers[15];
    int hold_cr;
    int hold_fr;
    int hold_ci;
    uint32_t fail_offset;
    int fail_read;
    uint32_t fail_read_offset;
    unsigned relax_calls;
    int w1c_semantics;
    int complete_identify;
    int identify_error;
    int task_file_error;
    int task_file_device_fault;
    uint32_t identify_bytes;
    editek_ahci_port_dma_resources_t *identify_resources;
    const uint8_t *expected_write_data;
    uint32_t expected_write_length;
    int write_data_matched;
    int fill_dma_buffer;
} port_mock_t;
static uint32_t port_mock_read(void *context, unsigned port, uint32_t offset) {
    port_mock_t *m=context;
    if (port!=2u || (offset&3u) || offset/4u>=15u ||
        (m->fail_read && offset==m->fail_read_offset)) return UINT32_MAX;
    return m->registers[offset/4u];
}
static int port_mock_write(void *context, unsigned port, uint32_t offset,
                           uint32_t value) {
    port_mock_t *m=context;
    if (port!=2u || (offset&3u) || offset/4u>=15u ||
        offset==m->fail_offset) return 0;
    if (m->w1c_semantics &&
        (offset==EDI_AHCI_PORT_REG_IS || offset==EDI_AHCI_PORT_REG_SERR)) {
        m->registers[offset/4u]=0u;
        return 1;
    }
    m->registers[offset/4u]=value;
    if (offset==EDI_AHCI_PORT_REG_CMD) {
        if (!m->hold_cr && (value&EDI_AHCI_PXCMD_ST))
            m->registers[offset/4u]|=EDI_AHCI_PXCMD_CR;
        if (!m->hold_cr && !(value&EDI_AHCI_PXCMD_ST))
            m->registers[offset/4u]&=~EDI_AHCI_PXCMD_CR;
        if (!m->hold_fr && (value&EDI_AHCI_PXCMD_FRE))
            m->registers[offset/4u]|=EDI_AHCI_PXCMD_FR;
        if (!m->hold_fr && !(value&EDI_AHCI_PXCMD_FRE))
            m->registers[offset/4u]&=~EDI_AHCI_PXCMD_FR;
    }
    if (offset==EDI_AHCI_PORT_REG_CI && (value&1u) &&
        m->complete_identify && !m->hold_ci) {
        if (m->identify_resources) {
            editek_ahci_command_header_t *headers =
                (editek_ahci_command_header_t *)m->identify_resources->command_list;
            headers[0].transferred_bytes=m->identify_bytes;
            uint8_t *dma=(uint8_t *)m->identify_resources->data_buffer;
            if (m->expected_write_data && m->expected_write_length) {
                m->write_data_matched=1;
                for (uint32_t i=0;i<m->expected_write_length;i++)
                    if (dma[i]!=m->expected_write_data[i])
                        m->write_data_matched=0;
            }
            if (m->fill_dma_buffer)
                for (uint32_t i=0;i<m->identify_bytes;i++) dma[i]=0xa5u;
        }
        m->registers[EDI_AHCI_PORT_REG_CI/4u]=0u;
        if (m->identify_error)
            m->registers[EDI_AHCI_PORT_REG_IS/4u]|=EDI_AHCI_PXIS_TFES;
        if (m->task_file_error)
            m->registers[EDI_AHCI_PORT_REG_TFD/4u]|=EDI_AHCI_PXTFD_ERR;
        if (m->task_file_device_fault)
            m->registers[EDI_AHCI_PORT_REG_TFD/4u]|=EDI_AHCI_PXTFD_DF;
    }
    return 1;
}
static void port_mock_relax(void *context) {
    ((port_mock_t *)context)->relax_calls++;
}
static void test_port_dma_program(void) {
    static uint8_t command_list[4096] __attribute__((aligned(4096)));
    static uint8_t received_fis[4096] __attribute__((aligned(4096)));
    static editek_ahci_command_table_t tables[16];
    static uint8_t data_buffer[4096] __attribute__((aligned(4096)));
    editek_ahci_port_dma_resources_t r={
        .command_list_physical=0x200000u,
        .received_fis_physical=0x201000u,
        .command_tables_physical=0x202000u,
        .data_buffer_physical=0x203000u,
        .command_list=command_list,
        .received_fis=received_fis,
        .command_tables=tables,
        .data_buffer=data_buffer,
        .command_table_pages=1u,
        .command_slots=8u,
        .dma_address_limit=EDI_AHCI_DMA_ADDRESS_LIMIT_32
    };
    port_mock_t mock={0};
    mock.fail_offset=UINT32_MAX;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_FRE|
        EDI_AHCI_PXCMD_CR|EDI_AHCI_PXCMD_FR;
    editek_ahci_port_mmio_ops_t ops={
        &mock,port_mock_read,port_mock_write,port_mock_relax
    };
    assert(editek_ahci_port_dma_program(&ops,2u,&r,8u)==
           EDI_AHCI_PORT_DMA_PROGRAM_OK);
    uint32_t command=mock.registers[EDI_AHCI_PORT_REG_CMD/4u];
    assert(!(command&(EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_FRE|
                      EDI_AHCI_PXCMD_CR|EDI_AHCI_PXCMD_FR)));
    assert(mock.registers[EDI_AHCI_PORT_REG_CLB/4u]==0x200000u);
    assert(mock.registers[EDI_AHCI_PORT_REG_CLBU/4u]==0u);
    assert(mock.registers[EDI_AHCI_PORT_REG_FB/4u]==0x201000u);
    assert(mock.registers[EDI_AHCI_PORT_REG_FBU/4u]==0u);
    assert(mock.registers[EDI_AHCI_PORT_REG_IE/4u]==0u);
    assert(mock.registers[EDI_AHCI_PORT_REG_IS/4u]==UINT32_MAX);
    assert(mock.registers[EDI_AHCI_PORT_REG_SERR/4u]==UINT32_MAX);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.hold_cr=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_port_dma_program(&ops,2u,&r,3u)==
           EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_STOP_TIMEOUT);
    assert(mock.relax_calls==3u);
    assert(mock.registers[EDI_AHCI_PORT_REG_CLB/4u]==0u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.hold_fr=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR;
    ops.context=&mock;
    assert(editek_ahci_port_dma_program(&ops,2u,&r,2u)==
           EDI_AHCI_PORT_DMA_PROGRAM_FIS_STOP_TIMEOUT);
    assert(mock.registers[EDI_AHCI_PORT_REG_CLB/4u]==0u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.registers[EDI_AHCI_PORT_REG_CI/4u]=1u;
    ops.context=&mock;
    assert(editek_ahci_port_dma_program(&ops,2u,&r,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_ACTIVE);
    assert(mock.registers[EDI_AHCI_PORT_REG_CLB/4u]==0u);
    assert(mock.registers[EDI_AHCI_PORT_REG_FB/4u]==0u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.registers[EDI_AHCI_PORT_REG_SACT/4u]=4u;
    ops.context=&mock;
    assert(editek_ahci_port_dma_program(&ops,2u,&r,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_ACTIVE);
    assert(mock.registers[EDI_AHCI_PORT_REG_CLB/4u]==0u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.fail_read=1;
    mock.fail_read_offset=EDI_AHCI_PORT_REG_CI;
    ops.context=&mock;
    assert(editek_ahci_port_dma_program(&ops,2u,&r,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_INVALID);
    assert(mock.registers[EDI_AHCI_PORT_REG_CLB/4u]==0u);
    assert(mock.registers[EDI_AHCI_PORT_REG_FB/4u]==0u);

    mock=(port_mock_t){0};
    mock.fail_offset=EDI_AHCI_PORT_REG_FB;
    ops.context=&mock;
    assert(editek_ahci_port_dma_program(&ops,2u,&r,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_WRITE_FAILED);

    editek_ahci_port_dma_resources_t invalid=r;
    invalid.command_list_physical++;
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    ops.context=&mock;
    assert(editek_ahci_port_dma_program(&ops,2u,&invalid,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_INVALID);
    assert(editek_ahci_port_dma_program(&ops,32u,&r,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_INVALID);
}

static void test_port_quiesce(void) {
    port_mock_t mock={0};
    mock.fail_offset=UINT32_MAX;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_FRE|
        EDI_AHCI_PXCMD_CR|EDI_AHCI_PXCMD_FR;
    editek_ahci_port_mmio_ops_t ops={
        &mock,port_mock_read,port_mock_write,port_mock_relax
    };
    assert(editek_ahci_port_quiesce(&ops,2u,8u)==
           EDI_AHCI_PORT_DMA_PROGRAM_OK);
    assert(!(mock.registers[EDI_AHCI_PORT_REG_CMD/4u]&
             (EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_FRE|
              EDI_AHCI_PXCMD_CR|EDI_AHCI_PXCMD_FR)));
    assert(mock.registers[EDI_AHCI_PORT_REG_IE/4u]==0u);
    assert(mock.registers[EDI_AHCI_PORT_REG_IS/4u]==UINT32_MAX);
    assert(mock.registers[EDI_AHCI_PORT_REG_SERR/4u]==UINT32_MAX);

    /* A stopped engine is not enough: outstanding CI/SACT bits mean the
       controller may still own command or queued-command DMA state. */
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.registers[EDI_AHCI_PORT_REG_CI/4u]=1u;
    ops.context=&mock;
    assert(editek_ahci_port_quiesce(&ops,2u,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_ACTIVE);
    assert(mock.registers[EDI_AHCI_PORT_REG_IE/4u]==0u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.registers[EDI_AHCI_PORT_REG_SACT/4u]=2u;
    ops.context=&mock;
    assert(editek_ahci_port_quiesce(&ops,2u,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_COMMAND_ACTIVE);

    /* An unreadable ownership register is not evidence that DMA is idle. */
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.fail_read=1;
    mock.fail_read_offset=EDI_AHCI_PORT_REG_CI;
    ops.context=&mock;
    assert(editek_ahci_port_quiesce(&ops,2u,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_INVALID);
    assert(mock.registers[EDI_AHCI_PORT_REG_IE/4u]==0u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.fail_read=1;
    mock.fail_read_offset=EDI_AHCI_PORT_REG_SACT;
    ops.context=&mock;
    assert(editek_ahci_port_quiesce(&ops,2u,4u)==
           EDI_AHCI_PORT_DMA_PROGRAM_INVALID);
    assert(mock.registers[EDI_AHCI_PORT_REG_IE/4u]==0u);
}

static void test_fis_engine(void) {
    port_mock_t mock={0};
    mock.fail_offset=UINT32_MAX;
    editek_ahci_port_mmio_ops_t ops={
        &mock,port_mock_read,port_mock_write,port_mock_relax
    };
    assert(editek_ahci_port_fis_start(&ops,2u,5u)==
           EDI_AHCI_FIS_ENGINE_OK);
    assert((mock.registers[EDI_AHCI_PORT_REG_CMD/4u]&
           (EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR))==
           (EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR));
    assert(!(mock.registers[EDI_AHCI_PORT_REG_CMD/4u]&EDI_AHCI_PXCMD_ST));
    assert(editek_ahci_port_fis_stop(&ops,2u,5u)==
           EDI_AHCI_FIS_ENGINE_OK);
    assert(!(mock.registers[EDI_AHCI_PORT_REG_CMD/4u]&
             (EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR)));

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.hold_fr=1;
    ops.context=&mock;
    assert(editek_ahci_port_fis_start(&ops,2u,3u)==
           EDI_AHCI_FIS_ENGINE_START_TIMEOUT);
    mock.hold_fr=0;
    assert(editek_ahci_port_fis_stop(&ops,2u,3u)==
           EDI_AHCI_FIS_ENGINE_OK);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.hold_fr=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR;
    ops.context=&mock;
    assert(editek_ahci_port_fis_stop(&ops,2u,2u)==
           EDI_AHCI_FIS_ENGINE_STOP_TIMEOUT);
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=EDI_AHCI_PXCMD_ST;
    ops.context=&mock;
    assert(editek_ahci_port_fis_start(&ops,2u,2u)==
           EDI_AHCI_FIS_ENGINE_INVALID);
    assert(editek_ahci_port_fis_start(&ops,32u,2u)==
           EDI_AHCI_FIS_ENGINE_INVALID);
}

static void test_identify_device(void) {
    static uint8_t command_list[4096] __attribute__((aligned(4096)));
    static uint8_t received_fis[4096] __attribute__((aligned(4096)));
    static editek_ahci_command_table_t tables[16];
    static uint8_t data_buffer[4096] __attribute__((aligned(4096)));
    editek_ahci_port_dma_resources_t resources={
        .command_list_physical=0x200000u,
        .received_fis_physical=0x201000u,
        .command_tables_physical=0x202000u,
        .data_buffer_physical=0x203000u,
        .command_list=command_list,
        .received_fis=received_fis,
        .command_tables=tables,
        .data_buffer=data_buffer,
        .command_table_pages=1u,
        .command_slots=8u,
        .dma_address_limit=EDI_AHCI_DMA_ADDRESS_LIMIT_32
    };
    port_mock_t mock={0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_bytes=512u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR;
    editek_ahci_port_mmio_ops_t ops={
        &mock,port_mock_read,port_mock_write,port_mock_relax
    };
    assert(editek_ahci_identify_device(&ops,2u,&resources,16u)==
           EDI_AHCI_IDENTIFY_OK);
    editek_ahci_command_header_t *headers=
        (editek_ahci_command_header_t *)resources.command_list;
    assert(headers[0].flags==5u && headers[0].prdt_length==1u);
    assert(headers[0].command_table_base==0x202000u);
    assert(headers[0].transferred_bytes==512u);
    assert(tables[0].command_fis[0]==0x27u);
    assert(tables[0].command_fis[1]==0x80u);
    assert(tables[0].command_fis[2]==0xecu);
    assert(tables[0].prdt[0].data_base==0x203000u);
    assert(tables[0].prdt[0].byte_count_and_interrupt==511u);
    assert((mock.registers[EDI_AHCI_PORT_REG_CMD/4u]&
            (EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR))==
           (EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR));

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR;
    mock.registers[EDI_AHCI_PORT_REG_TFD/4u]=EDI_AHCI_PXTFD_BSY;
    ops.context=&mock;
    assert(editek_ahci_identify_device(&ops,2u,&resources,3u)==
           EDI_AHCI_IDENTIFY_DEVICE_BUSY_TIMEOUT);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR;
    mock.registers[EDI_AHCI_PORT_REG_CI/4u]=1u;
    ops.context=&mock;
    assert(editek_ahci_identify_device(&ops,2u,&resources,3u)==
           EDI_AHCI_IDENTIFY_SLOT_BUSY);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_error=1;
    mock.identify_bytes=512u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|EDI_AHCI_PXCMD_ST|
        EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_identify_device(&ops,2u,&resources,4u)==
           EDI_AHCI_IDENTIFY_DEVICE_ERROR);

    /* IDENTIFY must reject TFD.DF even without TFES. */
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.task_file_device_fault=1;
    mock.identify_bytes=512u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|EDI_AHCI_PXCMD_ST|
        EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_identify_device(&ops,2u,&resources,4u)==
           EDI_AHCI_IDENTIFY_DEVICE_ERROR);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_bytes=128u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|EDI_AHCI_PXCMD_ST|
        EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_identify_device(&ops,2u,&resources,4u)==
           EDI_AHCI_IDENTIFY_SHORT_TRANSFER);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_bytes=513u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_identify_device(&ops,2u,&resources,4u)==
           EDI_AHCI_IDENTIFY_SHORT_TRANSFER);

    mock=(port_mock_t){0};
    mock.fail_offset=EDI_AHCI_PORT_REG_CI;
    mock.w1c_semantics=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|EDI_AHCI_PXCMD_ST|
        EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_identify_device(&ops,2u,&resources,4u)==
           EDI_AHCI_IDENTIFY_WRITE_FAILED);
}

static void test_dma_read_write_flush(void) {
    static uint8_t command_list[4096] __attribute__((aligned(4096)));
    static uint8_t received_fis[4096] __attribute__((aligned(4096)));
    static editek_ahci_command_table_t tables[16];
    static uint8_t data_buffer[4096] __attribute__((aligned(4096)));
    static uint8_t read_buffer[4096];
    static uint8_t write_buffer[4096];
    for (unsigned i=0;i<sizeof(write_buffer);i++) write_buffer[i]=0x5au;
    editek_ahci_port_dma_resources_t resources={
        .command_list_physical=0x200000u,
        .received_fis_physical=0x201000u,
        .command_tables_physical=0x202000u,
        .data_buffer_physical=0x203000u,
        .command_list=command_list,
        .received_fis=received_fis,
        .command_tables=tables,
        .data_buffer=data_buffer,
        .command_table_pages=1u,
        .command_slots=8u,
        .dma_address_limit=EDI_AHCI_DMA_ADDRESS_LIMIT_32
    };
    port_mock_t mock={0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_bytes=1024u;
    mock.identify_resources=&resources;
    mock.fill_dma_buffer=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR;
    editek_ahci_port_mmio_ops_t ops={
        &mock,port_mock_read,port_mock_write,port_mock_relax
    };
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,
             0x123456789abcu,2u,read_buffer,0,16u)==
           EDI_AHCI_DMA_COMMAND_OK);
    assert(resources.command_active==0u);
    for(unsigned i=0;i<1024u;i++) assert(read_buffer[i]==0xa5u);
    assert(tables[0].command_fis[2]==EDI_AHCI_CMD_READ_DMA_EXT);
    assert(tables[0].command_fis[4]==0xbcu);
    assert(tables[0].command_fis[5]==0x9au);
    assert(tables[0].command_fis[6]==0x78u);
    assert(tables[0].command_fis[8]==0x56u);
    assert(tables[0].command_fis[9]==0x34u);
    assert(tables[0].command_fis[10]==0x12u);
    assert(tables[0].command_fis[12]==2u);
    assert(tables[0].prdt[0].byte_count_and_interrupt==1023u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_bytes=4096u;
    mock.identify_resources=&resources;
    mock.expected_write_data=write_buffer;
    mock.expected_write_length=4096u;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,
             0x1234u,8u,write_buffer,1,16u)==
           EDI_AHCI_DMA_COMMAND_OK);
    assert(mock.write_data_matched);
    assert(tables[0].command_fis[2]==EDI_AHCI_CMD_WRITE_DMA_EXT);
    assert((tables[0].prdt[0].byte_count_and_interrupt)==4095u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_dma_flush(&ops,2u,&resources,
             EDI_AHCI_CMD_FLUSH_CACHE_EXT,8u)==
           EDI_AHCI_DMA_COMMAND_OK);
    assert(tables[0].command_fis[2]==EDI_AHCI_CMD_FLUSH_CACHE_EXT);
    assert(((editek_ahci_command_header_t *)resources.command_list)[0].prdt_length==0u);

    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_bytes=513u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,0,1u,
             read_buffer,0,8u)==EDI_AHCI_DMA_COMMAND_SHORT_TRANSFER);

    /* A completed command with TFES must not publish the DMA read buffer. */
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.identify_error=1;
    mock.identify_bytes=512u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    for(unsigned i=0;i<512u;i++) read_buffer[i]=0x7bu;
    ops.context=&mock;
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,0,1u,
             read_buffer,0,8u)==EDI_AHCI_DMA_COMMAND_DEVICE_ERROR);
    assert(resources.command_active==0u);
    for(unsigned i=0;i<512u;i++) assert(read_buffer[i]==0x7bu);

    /* TFD.ERR is independently fatal even if TFES was not raised. */
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.task_file_error=1;
    mock.identify_bytes=512u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    for(unsigned i=0;i<512u;i++) read_buffer[i]=0x7bu;
    ops.context=&mock;
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,0,1u,
             read_buffer,0,8u)==EDI_AHCI_DMA_COMMAND_DEVICE_ERROR);
    assert(resources.command_active==0u);
    for(unsigned i=0;i<512u;i++) assert(read_buffer[i]==0x7bu);

    /* TFD.DF is independently fatal even when TFES and TFD.ERR are clear. */
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.task_file_device_fault=1;
    mock.identify_bytes=512u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    for(unsigned i=0;i<512u;i++) read_buffer[i]=0x7bu;
    ops.context=&mock;
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,0,1u,
             read_buffer,0,8u)==EDI_AHCI_DMA_COMMAND_DEVICE_ERROR);
    assert(resources.command_active==0u);
    for(unsigned i=0;i<512u;i++) assert(read_buffer[i]==0x7bu);

    /* Cache flush must also fail on TFD.DF without a PxIS.TFES interrupt. */
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.complete_identify=1;
    mock.task_file_device_fault=1;
    mock.identify_bytes=512u;
    mock.identify_resources=&resources;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    ops.context=&mock;
    assert(editek_ahci_dma_flush(&ops,2u,&resources,
             EDI_AHCI_CMD_FLUSH_CACHE_EXT,8u)==
           EDI_AHCI_DMA_COMMAND_DEVICE_ERROR);
    assert(resources.command_active==0u);

    /* A timed-out command may still own the DMA buffer. The caller's
       destination must stay untouched and slot zero must remain marked busy;
       the block-device layer must fail closed rather than recycle the memory. */
    mock=(port_mock_t){0};
    mock.fail_offset=UINT32_MAX;
    mock.w1c_semantics=1;
    mock.hold_ci=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    for(unsigned i=0;i<512u;i++) read_buffer[i]=0x7bu;
    ops.context=&mock;
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,0,1u,
             read_buffer,0,4u)==EDI_AHCI_DMA_COMMAND_TIMEOUT);
    assert(mock.registers[EDI_AHCI_PORT_REG_CI/4u]&1u);
    assert(resources.command_active==1u);
    for(unsigned i=0;i<512u;i++) assert(read_buffer[i]==0x7bu);
    /* Even direct callers cannot reuse slot zero or its buffers. */
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,0,1u,
             read_buffer,0,8u)==EDI_AHCI_DMA_COMMAND_INVALID);
    assert(mock.registers[EDI_AHCI_PORT_REG_CI/4u]&1u);

    assert(editek_ahci_dma_read_write(&ops,2u,&resources,0,9u,
             read_buffer,0,8u)==EDI_AHCI_DMA_COMMAND_INVALID);
    assert(editek_ahci_dma_read_write(&ops,2u,&resources,
             0x0001000000000000ull,1u,read_buffer,0,8u)==
           EDI_AHCI_DMA_COMMAND_INVALID);
    assert(editek_ahci_dma_flush(&ops,2u,&resources,0x99u,8u)==
           EDI_AHCI_DMA_COMMAND_INVALID);
}

static void test_identify_sector_count(void) {
    uint16_t words[256]={0};
    uint64_t sectors=99u;
    words[83]=0x4400u; /* Valid word 83 with LBA48 support. */
    words[100]=0x5678u;
    words[101]=0x1234u;
    assert(editek_ahci_identify_sector_count(words,&sectors));
    assert(sectors==0x12345678ull);
    words[83]=0;
    words[49]=(1u<<9);
    words[60]=0x3456u;
    words[61]=0x0012u;
    assert(editek_ahci_identify_sector_count(words,&sectors));
    assert(sectors==0x00123456ull);
    words[60]=0; words[61]=0;
    sectors=77u;
    assert(!editek_ahci_identify_sector_count(words,&sectors));
    assert(sectors==77u);
}

int main(void) {
    test_identify_device();
    test_identify_sector_count();
    test_dma_read_write_flush();
    test_fis_engine();
    test_port_quiesce();
    test_port_dma_program();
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
    /* DMA ownership uncertainty must prevent allocator reuse. */
    resources.command_active=1u;
    assert(!editek_ahci_port_dma_release(&resources,&allocator));
    assert(used_count(&mock)==4u);
    resources.command_active=0u;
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
