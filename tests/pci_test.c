#include "pci.h"
#include "ahci.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint32_t cfg[256][32][8][16]; int reject_write; int apply_reject_write; unsigned writes; } mock_t;
static uint16_t rd16(void *ctx,uint8_t b,uint8_t d,uint8_t f,uint8_t o) {
    mock_t *m=ctx; return (uint16_t)(m->cfg[b][d][f][o/4] >> ((o&2u)*8u));
}
static int wr16(void *ctx,uint8_t b,uint8_t d,uint8_t f,uint8_t o,uint16_t v) {
    mock_t *m=ctx; int reject=m->reject_write;
    if(reject && !m->apply_reject_write) return 0;
    uint32_t *reg=&m->cfg[b][d][f][o/4];
    uint32_t shift=(uint32_t)(o&2u)*8u;
    *reg=(*reg & ~(0xffffu<<shift)) | ((uint32_t)v<<shift);
    ++m->writes; return reject ? 0 : 1;
}
static uint32_t rd(void *ctx,uint8_t b,uint8_t d,uint8_t f,uint8_t o) {
    mock_t *m=ctx; return m->cfg[b][d][f][o/4];
}
typedef struct { unsigned n; editek_pci_device_t items[4]; } results_t;
static int visit(void *ctx,const editek_pci_device_t *p) {
    results_t *r=ctx; if(r->n<4) r->items[r->n]=*p; ++r->n; return 1;
}
static void add(mock_t *m,uint8_t b,uint8_t d,uint8_t f,uint16_t ven,
                uint16_t dev,uint8_t cls,uint8_t sub,uint8_t hdr) {
    m->cfg[b][d][f][0]=(uint32_t)ven|((uint32_t)dev<<16);
    m->cfg[b][d][f][2]=(uint32_t)cls<<24|(uint32_t)sub<<16;
    m->cfg[b][d][f][3]=(uint32_t)hdr<<16;
}
int main(void) {
    uint64_t ahci_abar = 0;
    assert(editek_ahci_decode_abar(0xFEBF0000u, &ahci_abar));
    assert(ahci_abar == 0xFEBF0000u);
    assert(editek_ahci_decode_abar(0xFEBF0008u, &ahci_abar));
    assert(ahci_abar == 0xFEBF0000u);
    assert(!editek_ahci_decode_abar(0u, &ahci_abar));
    assert(!editek_ahci_decode_abar(0x1001u, &ahci_abar));
    assert(!editek_ahci_decode_abar(0x1002u, &ahci_abar));
    assert(!editek_ahci_decode_abar(0x1004u, &ahci_abar));
    assert(!editek_ahci_decode_abar(0x1006u, &ahci_abar));
    assert(!editek_ahci_decode_abar(0x1000u, 0));
    assert(EDI_AHCI_MMIO_MIN_SIZE == 0x1100u);
    assert(editek_ahci_cap_port_count(31u) == 32u);
    assert(editek_ahci_cap_command_slots(7u << 8) == 8u);
    assert(editek_ahci_has_64bit_dma(EDI_AHCI_CAP_S64A));
    assert(editek_ahci_has_ncq(EDI_AHCI_CAP_SNCQ));
    assert(editek_ahci_port_implemented(0x80000001u, 31u));
    assert(!editek_ahci_port_implemented(0xFFFFFFFFu, 32u));
    assert(editek_pci_ide_compatibility_channels(1,1,0)==3);
    assert(editek_pci_ide_compatibility_channels(1,1,1)==2);
    assert(editek_pci_ide_compatibility_channels(1,1,4)==1);
    assert(editek_pci_ide_compatibility_channels(1,1,5)==0);
    assert(editek_pci_ide_compatibility_channels(1,6,0)==0);
    assert(editek_pci_is_ahci_controller(1,6));
    assert(editek_pci_is_ahci_1_0_controller(1,6,1));
    assert(!editek_pci_is_ahci_1_0_controller(1,6,0));
    assert(!editek_pci_is_ahci_1_0_controller(1,6,2));
    assert(!editek_pci_is_ahci_1_0_controller(1,1,1));
    assert(editek_pci_command_memory_space_enabled(
        editek_pci_command_enable_memory_space(0x0005u)));
    assert(editek_pci_command_enable_memory_space(0x0005u) == 0x0007u);
    assert(editek_pci_command_enable_memory_space(0x0007u) == 0x0007u);
    static mock_t cfgmock;
    cfgmock.cfg[0][5][0][1]=0xA5A50005u;
    assert(editek_pci_enable_memory_space(rd16,wr16,&cfgmock,0,5,0));
    assert(rd16(&cfgmock,0,5,0,0x04)==0x0007u);
    assert(cfgmock.writes==1u);
    assert((cfgmock.cfg[0][5][0][1]>>16)==0xA5A5u);
    assert(editek_pci_enable_memory_space(rd16,wr16,&cfgmock,0,5,0));
    assert(cfgmock.writes==1u);
    cfgmock.reject_write=1;
    cfgmock.cfg[0][6][0][1]=0x00000001u;
    assert(!editek_pci_enable_memory_space(rd16,wr16,&cfgmock,0,6,0));
    assert(!editek_pci_enable_memory_space(0,wr16,&cfgmock,0,6,0));
    cfgmock.reject_write=0;
    cfgmock.cfg[0][7][0][1]=0xBEEF0001u;
    assert(editek_pci_enable_bus_master(rd16,wr16,&cfgmock,0,7,0));
    assert(rd16(&cfgmock,0,7,0,0x04)==0x0005u);
    assert((cfgmock.cfg[0][7][0][1]>>16)==0xBEEFu);
    unsigned writes_after_enable=cfgmock.writes;
    assert(editek_pci_enable_bus_master(rd16,wr16,&cfgmock,0,7,0));
    assert(cfgmock.writes==writes_after_enable);
    assert(editek_pci_disable_bus_master(rd16,wr16,&cfgmock,0,7,0));
    assert(rd16(&cfgmock,0,7,0,0x04)==0x0001u);
    cfgmock.cfg[0][8][0][1]=0xCAFE0005u;
    cfgmock.reject_write=1;
    assert(!editek_pci_disable_bus_master(rd16,wr16,&cfgmock,0,8,0));
    assert(rd16(&cfgmock,0,8,0,0x04)==0x0005u);
    cfgmock.reject_write=0;
    assert(editek_pci_disable_bus_master(rd16,wr16,&cfgmock,0,8,0));
    assert(rd16(&cfgmock,0,8,0,0x04)==0x0001u);
    assert((cfgmock.cfg[0][8][0][1]>>16)==0xCAFEu);
    /* Simulate an accessor that applies the enable write but reports failure.
       The caller must treat bus-master state as uncertain and verify disable
       before releasing any DMA memory. */
    cfgmock.cfg[0][9][0][1]=0xFACE0001u;
    cfgmock.reject_write=1;
    cfgmock.apply_reject_write=1;
    assert(!editek_pci_enable_bus_master(rd16,wr16,&cfgmock,0,9,0));
    assert(rd16(&cfgmock,0,9,0,0x04)==0x0005u);
    cfgmock.reject_write=0;
    cfgmock.apply_reject_write=0;
    assert(editek_pci_disable_bus_master(rd16,wr16,&cfgmock,0,9,0));
    assert(rd16(&cfgmock,0,9,0,0x04)==0x0001u);
    assert((cfgmock.cfg[0][9][0][1]>>16)==0xFACEu);
    assert(!editek_pci_disable_bus_master(0,wr16,&cfgmock,0,7,0));
    assert(!editek_pci_is_ahci_controller(1,1));
    assert(editek_pci_is_nvme_controller(1,8));
    assert(!editek_pci_is_nvme_controller(1,6));
    static mock_t m; results_t r={0};
    add(&m,0,1,0,0x1234,0x5678,0x02,0x00,0x80);
    add(&m,0,1,1,0xabcd,0x1000,0x01,0x06,0x00);
    add(&m,2,4,0,0x1af4,0x1001,0x02,0x00,0x00);
    m.cfg[0][1][0][4]=0x00000007;
    m.cfg[0][1][0][15]=0x0000010b;
    assert(editek_pci_enumerate(rd,&m,visit,&r)==3);
    assert(r.n==3);
    assert(r.items[0].bus==0&&r.items[0].device==1&&r.items[0].function==0);
    assert(r.items[0].vendor_id==0x1234&&r.items[0].device_id==0x5678);
    assert(r.items[0].class_code==2&&r.items[0].header_type==0x80);
    assert(r.items[0].bars[0]==7);
    assert(r.items[1].function==1&&r.items[1].class_code==1);
    assert(r.items[2].bus==2&&r.items[2].vendor_id==0x1af4);
    assert(editek_pci_enumerate(0,&m,visit,&r)==0);
    puts("PCI enumeration tests passed");
    return 0;
}
