#include "pci.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint32_t cfg[256][32][8][16]; unsigned writes; } mock_t;
static uint32_t rd(void *ctx,uint8_t b,uint8_t d,uint8_t f,uint8_t o) {
    mock_t *m=ctx; return m->cfg[b][d][f][o/4];
}
static int wr(void *ctx,uint8_t b,uint8_t d,uint8_t f,uint8_t o,
                   uint32_t value) {
    mock_t *m=ctx;
    if (o & 3u) return 0;
    m->cfg[b][d][f][o/4]=value;
    ++m->writes;
    return 1;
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
    /* MMIO decode is enabled first; DMA bus mastering is a separate step. */
    m.cfg[0][1][1][1]=0xA5A50001u;
    assert(editek_pci_enable_mmio_decode(rd,wr,&m,0,1,1));
    assert(m.cfg[0][1][1][1]==0x00000003u);
    assert(editek_pci_enable_bus_master(rd,wr,&m,0,1,1));
    assert(m.cfg[0][1][1][1]==0x00000007u);
    assert(m.writes==2u);
    assert(!editek_pci_enable_mmio_bus_master(rd,wr,&m,0,32,1));
    puts("PCI enumeration tests passed");
    return 0;
}
