#include "ahci_blockdev.h"
#include "partition.h"
#include "fat32.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t registers[15];
    editek_ahci_port_dma_resources_t *resources;
    unsigned command_count;
    unsigned flush_count;
    uint32_t fail_offset;
    int hold_ci;
    int command_error;
    unsigned ci_write_count;
    const uint8_t *expected_write;
    uint32_t expected_write_offset;
    int write_data_ok;
    uint8_t *disk;
    uint64_t disk_sector_count;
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
        ++m->ci_write_count;
        if(m->hold_ci) return 1; /* Simulate a controller that never completes. */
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
            if(m->disk &&
               (table->command_fis[2]==EDI_AHCI_CMD_READ_DMA_EXT ||
                table->command_fis[2]==EDI_AHCI_CMD_WRITE_DMA_EXT)) {
                uint64_t lba=(uint64_t)table->command_fis[4] |
                    ((uint64_t)table->command_fis[5]<<8) |
                    ((uint64_t)table->command_fis[6]<<16) |
                    ((uint64_t)table->command_fis[8]<<24) |
                    ((uint64_t)table->command_fis[9]<<32) |
                    ((uint64_t)table->command_fis[10]<<40);
                uint32_t sectors=(uint32_t)table->command_fis[12] |
                    ((uint32_t)table->command_fis[13]<<8);
                if(!sectors || bytes!=sectors*BLOCKDEV_SECTOR_SIZE ||
                   lba>=m->disk_sector_count ||
                   sectors>m->disk_sector_count-lba) return 0;
                uint8_t *disk_bytes=m->disk+lba*BLOCKDEV_SECTOR_SIZE;
                if(table->command_fis[2]==EDI_AHCI_CMD_READ_DMA_EXT)
                    for(uint32_t i=0;i<bytes;i++)dma[i]=disk_bytes[i];
                else
                    for(uint32_t i=0;i<bytes;i++)disk_bytes[i]=dma[i];
            } else if(table->command_fis[2]==EDI_AHCI_CMD_READ_DMA_EXT) {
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
        if(m->command_error)
            m->registers[EDI_AHCI_PORT_REG_IS/4u]|=EDI_AHCI_PXIS_TFES;
    }
    return 1;
}


static void put16(uint8_t *p,uint16_t value) {
    p[0]=(uint8_t)value; p[1]=(uint8_t)(value>>8);
}
static void put32(uint8_t *p,uint32_t value) {
    p[0]=(uint8_t)value; p[1]=(uint8_t)(value>>8);
    p[2]=(uint8_t)(value>>16); p[3]=(uint8_t)(value>>24);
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

    /* A timed-out DMA command must permanently fail-close this block device.
       PxCI remains active, the read buffer stays unchanged, and later calls
       must not submit another command or recycle controller-owned DMA memory. */
    /* Use an independent resource-state record: the preceding rejected
       CI write deliberately leaves its own allocation pinned fail-closed. */
    editek_ahci_port_dma_resources_t timeout_resources=resources;
    timeout_resources.command_active=0u;
    mock.resources=&timeout_resources;
    editek_ahci_blockdev_context_t timeout_context;
    block_device_t timeout_device;
    assert(editek_ahci_blockdev_init(&timeout_device,&timeout_context,
             "AHCI-TIMEOUT",&ops,1u,&timeout_resources,100u,
             EDI_AHCI_CMD_FLUSH_CACHE_EXT,1));
    mock=(blockdev_mock_t){0};
    mock.resources=&timeout_resources;
    mock.fail_offset=UINT32_MAX;
    mock.hold_ci=1;
    mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    for(unsigned i=0;i<512u;i++) read_buffer[i]=0x7bu;
    assert(!blockdev_read(&timeout_device,0u,1u,read_buffer));
    assert(timeout_context.failed);
    assert(mock.registers[EDI_AHCI_PORT_REG_CI/4u]&1u);
    for(unsigned i=0;i<512u;i++) assert(read_buffer[i]==0x7bu);
    unsigned timed_out_submissions=mock.ci_write_count;
    assert(timed_out_submissions==1u);
    assert(!blockdev_read(&timeout_device,1u,1u,read_buffer));
    assert(!blockdev_write(&timeout_device,1u,1u,write_buffer));
    assert(!blockdev_flush(&timeout_device));
    assert(mock.ci_write_count==timed_out_submissions);

    /* A failed cache flush after a completed write must fail-close the
       device: callers must not mistake later writes for durable storage. */
    editek_ahci_port_dma_resources_t flush_failure_resources=resources;
    flush_failure_resources.command_active=0u;
    blockdev_mock_t flush_failure_mock={0};
    flush_failure_mock.resources=&flush_failure_resources;
    flush_failure_mock.fail_offset=UINT32_MAX;
    flush_failure_mock.expected_write=write_buffer;
    flush_failure_mock.write_data_ok=1;
    editek_ahci_port_mmio_ops_t flush_failure_ops={
        &flush_failure_mock,mock_read,mock_write,0
    };
    editek_ahci_blockdev_context_t flush_failure_context;
    block_device_t flush_failure_device;
    assert(editek_ahci_blockdev_init(&flush_failure_device,
             &flush_failure_context,"AHCI-FLUSH-FAIL",&flush_failure_ops,
             1u,&flush_failure_resources,100u,
             EDI_AHCI_CMD_FLUSH_CACHE_EXT,1));
    flush_failure_mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    assert(blockdev_write(&flush_failure_device,3u,1u,write_buffer));
    assert(flush_failure_mock.write_data_ok);
    flush_failure_mock.hold_ci=1;
    assert(!blockdev_flush(&flush_failure_device));
    assert(flush_failure_context.failed);
    assert(flush_failure_resources.command_active);
    assert(flush_failure_mock.registers[EDI_AHCI_PORT_REG_CI/4u]&1u);
    unsigned failed_flush_submissions=flush_failure_mock.ci_write_count;
    assert(failed_flush_submissions==2u);
    assert(!blockdev_read(&flush_failure_device,3u,1u,read_buffer));
    assert(!blockdev_write(&flush_failure_device,4u,1u,write_buffer));
    assert(!blockdev_flush(&flush_failure_device));
    assert(flush_failure_mock.ci_write_count==failed_flush_submissions);

    /* A completed SATA command reporting TFES must fail-close the disk. */
    editek_ahci_port_dma_resources_t device_error_resources=resources;
    device_error_resources.command_active=0u;
    blockdev_mock_t device_error_mock={0};
    device_error_mock.resources=&device_error_resources;
    device_error_mock.fail_offset=UINT32_MAX;
    device_error_mock.command_error=1;
    editek_ahci_port_mmio_ops_t device_error_ops={
        &device_error_mock,mock_read,mock_write,0
    };
    editek_ahci_blockdev_context_t device_error_context;
    block_device_t device_error_device;
    assert(editek_ahci_blockdev_init(&device_error_device,
             &device_error_context,"AHCI-DEVICE-ERR",&device_error_ops,
             1u,&device_error_resources,100u,
             EDI_AHCI_CMD_FLUSH_CACHE_EXT,1));
    device_error_mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR|
        EDI_AHCI_PXCMD_ST|EDI_AHCI_PXCMD_CR;
    memset(read_buffer,0x7bu,sizeof(read_buffer));
    assert(!blockdev_read(&device_error_device,3u,1u,read_buffer));
    assert(device_error_context.failed);
    assert(device_error_resources.command_active==0u);
    for(unsigned i=0;i<BLOCKDEV_SECTOR_SIZE;i++)
        assert(read_buffer[i]==0x7bu);
    unsigned failed_command_submissions=device_error_mock.ci_write_count;
    assert(failed_command_submissions==1u);
    assert(!blockdev_read(&device_error_device,3u,1u,read_buffer));
    assert(!blockdev_write(&device_error_device,4u,1u,write_buffer));
    assert(!blockdev_flush(&device_error_device));
    assert(device_error_mock.ci_write_count==failed_command_submissions);

    /* Exercise the real partition scanner and bounded view over AHCI I/O. */
    static uint8_t integration_disk[4096u*BLOCKDEV_SECTOR_SIZE];
    memset(integration_disk,0,sizeof(integration_disk));
    integration_disk[510]=0x55u;
    integration_disk[511]=0xaau;
    integration_disk[446u+4u]=0x0cu;
    integration_disk[446u+8u]=0x00u;
    integration_disk[446u+9u]=0x08u; /* Partition starts at LBA 2048. */
    integration_disk[446u+12u]=0x00u;
    integration_disk[446u+13u]=0x08u; /* 2048 sectors. */
    /* Keep this integration path independent of the earlier simulated
       failed doorbell, which correctly pins its own DMA resource state. */
    editek_ahci_port_dma_resources_t partition_resources=resources;
    partition_resources.command_active=0u;
    blockdev_mock_t partition_mock={0};
    partition_mock.resources=&partition_resources;
    partition_mock.fail_offset=UINT32_MAX;
    partition_mock.disk=integration_disk;
    partition_mock.disk_sector_count=4096u;
    editek_ahci_port_mmio_ops_t partition_ops={
        &partition_mock,mock_read,mock_write,0
    };
    editek_ahci_blockdev_context_t partition_context;
    block_device_t ahci_disk;
    assert(editek_ahci_blockdev_init(&ahci_disk,&partition_context,
             "AHCI-PART",&partition_ops,1u,&partition_resources,4096u,
             EDI_AHCI_CMD_FLUSH_CACHE_EXT,1));
    partition_mock.registers[EDI_AHCI_PORT_REG_CMD/4u]=
        EDI_AHCI_PXCMD_FRE|EDI_AHCI_PXCMD_FR;
    mbr_partition_t partitions[4];
    assert(partition_scan_mbr(&ahci_disk,partitions,4u)==1u);
    assert(partitions[0].start_lba==2048u);
    assert(partitions[0].sector_count==2048u);
    partition_blockdev_t partition_view;
    assert(partition_view_init(&partition_view,&ahci_disk,
             partitions[0].start_lba,partitions[0].sector_count));
    uint8_t partition_payload[BLOCKDEV_SECTOR_SIZE];
    uint8_t partition_recovered[BLOCKDEV_SECTOR_SIZE];
    memset(partition_payload,0x6du,sizeof(partition_payload));
    assert(blockdev_write(&partition_view.device,7u,1u,partition_payload));
    assert(memcmp(integration_disk+(2048u+7u)*BLOCKDEV_SECTOR_SIZE,
                  partition_payload,sizeof(partition_payload))==0);
    memset(partition_recovered,0,sizeof(partition_recovered));
    assert(blockdev_read(&partition_view.device,7u,1u,partition_recovered));
    assert(memcmp(partition_payload,partition_recovered,
                  sizeof(partition_payload))==0);
    assert(blockdev_flush(&partition_view.device));
    assert(integration_disk[510]==0x55u&&integration_disk[511]==0xaau);

    /* Exercise FAT32 create/write/read/remount through AHCI DMA and the
       bounded partition view, not a separate memory-disk implementation. */
    uint8_t *volume=integration_disk+2048u*BLOCKDEV_SECTOR_SIZE;
    memset(volume,0,128u*BLOCKDEV_SECTOR_SIZE);
    put16(volume+11u,512u);
    volume[13u]=1u;
    put16(volume+14u,1u);
    volume[16u]=1u;
    put32(volume+32u,128u);
    put32(volume+36u,1u);
    put32(volume+44u,2u);
    volume[510u]=0x55u; volume[511u]=0xaau;
    put32(volume+BLOCKDEV_SECTOR_SIZE+0u,0x0FFFFFF8u);
    put32(volume+BLOCKDEV_SECTOR_SIZE+4u,0xFFFFFFFFu);
    put32(volume+BLOCKDEV_SECTOR_SIZE+8u,0x0FFFFFFFu);

    fat32_fs_t fat;
    memset(&fat,0,sizeof(fat));
    assert(fat32_mount(&fat,&partition_view.device));
    fat32_dirent_t root={0},created={0},listed[4];
    root.first_cluster=fat.root_cluster;
    assert(fat32_create_file(&fat,NULL,"PERSIST.TXT",&created));
    uint8_t payload[700],recovered[700];
    for(unsigned i=0;i<sizeof(payload);i++)payload[i]=(uint8_t)(i*7u+3u);
    assert(fat32_write_file(&fat,&created,payload,sizeof(payload)));
    assert(blockdev_flush(&partition_view.device));
    fat32_fs_t remounted;
    memset(&remounted,0,sizeof(remounted));
    assert(fat32_mount(&remounted,&partition_view.device));
    size_t listed_count=0u;
    assert(fat32_list_root(&remounted,listed,4u,&listed_count));
    assert(listed_count==1u);
    assert(strcmp(listed[0].name,"PERSIST.TXT")==0);
    assert(listed[0].size==sizeof(payload));
    memset(recovered,0,sizeof(recovered));
    assert(fat32_read_file(&remounted,&listed[0],0u,recovered,sizeof(recovered)));
    assert(memcmp(payload,recovered,sizeof(payload))==0);
    assert(blockdev_flush(&partition_view.device));

    puts("AHCI block-device integration tests passed");
    return 0;
}
