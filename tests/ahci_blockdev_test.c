#include "ahci_blockdev.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint32_t registers[15];
    editek_ahci_port_dma_resources_t *resources;
    unsigned command_count;
    unsigned flush_count;
    uint32_t fail_offset;
    const uint8_t *expected_write;
    uint32_t expected_write_offset;
    int write_data_ok;
} blockdev_mock_t;

static uint32_t mock_read(void *context,unsigned port,uint32_t offset) {
    blockdev_mock_t *m=context;
    if(port!=1u||(offset&3u)||offset/4u>=15u)return UINT32_MAX;
    return m->registers[offset/4u];
}
static int mock_write(void *context,unsigned port,uint32_t offset,uint32_t value) {
    blockdev_mock_t *m=context;
    if(port!=1u||(offset&3u)||offset/4u>=15u||offset==m->fail_offset)return 0;
    if(offset==EDI_AHCI_PORT_REG_IS||offset==EDI_AHCI_PORT_REG_SERR) {
        m->registers[offset/4u]=0u; return 1;
    }
    m->registers[offset/4u]=value;
    if(offset==EDI_AHCI_PORT_REG_CMD) {
        if(value&EDI_AHCI_PXCMD_ST)m->registers[offset/4u]|=EDI_AHCI_PXCMD_CR;
        else m->registers[offset/4u]&=~EDI_AHCI_PXCMD_CR;
        if(value&EDI_AHCI_PXCMD_FRE)m->registers[offset/4u]|=EDI_AHCI_PXCMD_FR;
        else m->registers[offset/4u]&=~EDI_AHCI_PXCMD_FR;
    }
    if(offset==EDI_AHCI_PORT_REG_CI&&(value&1u)) {
        editek_ahci_command_header_t *headers=
            (editek_ahci_command_header_t *)m->resources->command_list;
        editek_ahci_command_table_t *table=m->resources->command_tables;
        if(table->command_fis[2]==EDI_AHCI_CMD_FLUSH_CACHE_EXT||
           table->command_fis[2]==EDI_AHCI_CMD_FLUSH_CACHE) {
            ++m->flush_count;
        } else {
            uint32_t bytes=table->prdt[0].byte_count_and_interrupt+1u;
            headers[0].transferred_bytes=bytes;
            uint8_t *dma=m->resources->data_buffer;
            if(table->command_fis[2]==EDI_AHCI_CMD_READ_DMA_EXT) {
                uint8_t pattern=(uint8_t)(0x40u+m->command_count);
                for(uint32_t i=0;i<bytes;i++)dma[i]=pattern;
            } else if(table->command_fis[2]==EDI_AHCI_CMD_WRITE_DMA_EXT) {
                m->write_data_ok=1;
                for(uint32_t i=0;i<bytes;i++)
                    if(dma[i]!=m->expected_write[m->expected_write_offset+i])
                        m->write_data_ok=0;
                m->expected_write_offset+=bytes;
            }
            ++m->command_count;
        }
        m->registers[EDI_AHCI_PORT_REG_CI/4u]=0u;
    }
    return 1;
}

int main(void) {
    static uint8_t command_list[4096] __attribute__((aligned(4096)));
    static uint8_t received_fis[4096] __attribute__((aligned(4096)));
    static editek_ahci_command_table_t tables[16];
    static uint8_t dma_buffer[4096] __attribute__((aligned(4096)));
    static uint8_t read_buffer[10u*512u];
    static uint8_t write_buffer[10u*512u];
    for(unsigned i=0;i<sizeof(write_buffer);i++)write_buffer[i]=(uint8_t)i;
    editek_ahci_port_dma_resources_t resources={
        .command_list_physical=0x200000u,.received_fis_physical=0x201000u,
        .command_tables_physical=0x202000u,.data_buffer_physical=0x203000u,
        .command_list=command_list,.received_fis=received_fis,
        .command_tables=tables,.data_buffer=dma_buffer,
        .command_table_pages=1u,.command_slots=8u,
        .dma_address_limit=EDI_AHCI_DMA_ADDRESS_LIMIT_32
    };
    blockdev_mock_t mock={0};
    mock.resources=&resources;
    mock.fail_offset=UINT32_MAX;
    editek_ahci_port_mmio_ops_t ops={&mock,mock_read,mock_write,0};
    editek_ahci_blockdev_context_t context;
    block_device_t device;
    assert(editek_ahci_blockdev_init(&device,&context,"AHCI1",&ops,1u,
                                     &resources,100000u,
                                     EDI_AHCI_CMD_FLUSH_CACHE_EXT,1));
    assert(device.read&&device.write&&device.flush);
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR;
    assert(blockdev_read(&device,100u,10u,read_buffer));
    assert(mock.command_count==2u);
    for(unsigned i=0;i<8u*512u;i++)assert(read_buffer[i]==0x40u);
    for(unsigned i=8u*512u;i<10u*512u;i++)assert(read_buffer[i]==0x41u);
    mock.write_data_ok=1;
    mock.expected_write=write_buffer;
    assert(blockdev_write(&device,200u,10u,write_buffer));
    assert(mock.command_count==4u);
    assert(mock.write_data_ok&&mock.expected_write_offset==sizeof(write_buffer));
    assert(blockdev_flush(&device));
    assert(mock.flush_count==1u);
    assert(!blockdev_read(&device,99999u,2u,read_buffer));
    assert(!blockdev_write(&device,0u,0u,write_buffer));

    editek_ahci_blockdev_context_t readonly_context;
    block_device_t readonly_device;
    assert(editek_ahci_blockdev_init(&readonly_device,&readonly_context,
             "AHCI-RO",&ops,1u,&resources,100u,0u,0));
    assert(readonly_device.read&&readonly_device.write==0);
    assert(blockdev_flush(&readonly_device));
    assert(!blockdev_write(&readonly_device,0u,1u,write_buffer));

    editek_ahci_blockdev_context_t failed_context;
    block_device_t failed_device;
    assert(editek_ahci_blockdev_init(&failed_device,&failed_context,
             "AHCI-FAIL",&ops,1u,&resources,100u,
             EDI_AHCI_CMD_FLUSH_CACHE_EXT,1));
    failed_context.busy=1u;
    assert(!blockdev_read(&failed_device,0u,1u,read_buffer));
    failed_context.busy=0u;
    mock.fail_offset=EDI_AHCI_PORT_REG_CI;
    assert(!blockdev_read(&failed_device,0u,1u,read_buffer));
    assert(failed_context.failed);
    mock.fail_offset=UINT32_MAX;
    assert(!blockdev_read(&failed_device,0u,1u,read_buffer));

    puts("AHCI block-device integration tests passed");
    return 0;
}
