#include "install_gpt.h"
#include "partition.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_SECTORS 1181729u
#define SLOT_COUNT 70u
typedef struct { uint64_t lba[SLOT_COUNT]; uint8_t data[SLOT_COUNT][512]; size_t used; int writes; int fail_write_at; int flushes; int fail_flush_at; } mock_t;
static int mock_read(block_device_t *d,uint64_t lba,uint32_t count,void *out) {
    mock_t *m=d->context; uint8_t *p=out;
    for(uint32_t n=0;n<count;++n) {
        memset(p+(size_t)n*512u,0,512u);
        for(size_t i=0;i<m->used;++i) if(m->lba[i]==lba+n) {
            memcpy(p+(size_t)n*512u,m->data[i],512u); break;
        }
    }
    return 1;
}
static int mock_write(block_device_t *d,uint64_t lba,uint32_t count,const void *in) {
    mock_t *m=d->context; const uint8_t *p=in;
    ++m->writes;
    if(m->fail_write_at && m->writes==m->fail_write_at) return 0;
    for(uint32_t n=0;n<count;++n) {
        size_t i=0;
        while(i<m->used && m->lba[i]!=lba+n) ++i;
        if(i==m->used) { if(m->used==SLOT_COUNT) return 0; m->lba[i]=lba+n; ++m->used; }
        memcpy(m->data[i],p+(size_t)n*512u,512u);
    }
    return 1;
}
static int mock_flush(block_device_t *d) {
    mock_t *m=d->context; ++m->flushes;
    return !(m->fail_flush_at && m->flushes==m->fail_flush_at);
}
static void make_guids(uint8_t disk[16],uint8_t esp[16],uint8_t sys[16]) {
    memset(disk,0x11,16); memset(esp,0x22,16); memset(sys,0x33,16);
}
static void test_gpt_write_and_scan(void) {
    mock_t m={0}; block_device_t d={"mock-gpt",TEST_SECTORS,mock_read,mock_write,mock_flush,&m};
    editek_install_layout_t l; uint8_t dg[16],eg[16],sg[16];
    mbr_partition_t parts[4]; make_guids(dg,eg,sg);
    assert(editek_install_layout_plan(TEST_SECTORS,&l));
    assert(editek_install_gpt_write(&d,&l,dg,eg,sg));
    assert(m.writes==5 && m.flushes==3);
    assert(partition_scan(&d,parts,4u)==2u);
    assert(partition_is_efi_system_partition(&parts[0]));
    assert(parts[0].start_lba==l.esp_start_lba);
    assert(parts[0].sector_count==l.esp_sector_count);
    assert(parts[1].start_lba==l.system_start_lba);
    assert(parts[1].sector_count==l.system_sector_count);
    assert(m.data[0][510]==0u || m.used>0u);
}
static void test_rejects_bad_inputs_without_writes(void) {
    mock_t m={0}; block_device_t d={"mock-gpt",TEST_SECTORS,mock_read,mock_write,mock_flush,&m};
    editek_install_layout_t l; uint8_t dg[16],eg[16],sg[16]; make_guids(dg,eg,sg);
    assert(editek_install_layout_plan(TEST_SECTORS,&l));
    assert(!editek_install_gpt_write(&d,&l,dg,eg,eg));
    assert(m.writes==0);
    l.system_start_lba++;
    assert(!editek_install_gpt_write(&d,&l,dg,eg,sg));
    assert(m.writes==0);
    d.flush=NULL;
    assert(!editek_install_gpt_write(&d,&l,dg,eg,sg));
    assert(m.writes==0);
}
static void test_reports_write_and_flush_failures(void) {
    for(int fail=1;fail<=5;++fail) {
        mock_t m={0}; block_device_t d={"mock-gpt",TEST_SECTORS,mock_read,mock_write,mock_flush,&m};
        editek_install_layout_t l; uint8_t dg[16],eg[16],sg[16]; make_guids(dg,eg,sg);
        assert(editek_install_layout_plan(TEST_SECTORS,&l));
        m.fail_write_at=fail;
        assert(!editek_install_gpt_write(&d,&l,dg,eg,sg));
    }
    for(int fail=1;fail<=3;++fail) {
        mock_t m={0}; block_device_t d={"mock-gpt",TEST_SECTORS,mock_read,mock_write,mock_flush,&m};
        editek_install_layout_t l; uint8_t dg[16],eg[16],sg[16]; make_guids(dg,eg,sg);
        assert(editek_install_layout_plan(TEST_SECTORS,&l));
        m.fail_flush_at=fail;
        assert(!editek_install_gpt_write(&d,&l,dg,eg,sg));
    }
}
int main(void) {
    test_gpt_write_and_scan();
    test_rejects_bad_inputs_without_writes();
    test_reports_write_and_flush_failures();
    puts("EDITEK INSTALL GPT WRITER TEST: PASS");
    return 0;
}
