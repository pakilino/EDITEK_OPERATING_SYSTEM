#include "block.h"
#include "net.h"
#include "apps.h"
#include "security.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int read_calls, write_calls;
static int mock_read(void *ctx,uint64_t lba,uint32_t count,void *buf) {
    (void)ctx;(void)lba;(void)count;(void)buf;++read_calls;return 1;
}
static int mock_write(void *ctx,uint64_t lba,uint32_t count,const void *buf) {
    (void)ctx;(void)lba;(void)count;(void)buf;++write_calls;return 1;
}
int main(void) {
    editek_block_device_t disk={0,128,512,mock_read,mock_write};
    uint8_t sector[512]={0};
    assert(editek_block_read(&disk,0,1,sector));
    assert(editek_block_write(&disk,127,1,sector));
    assert(!editek_block_read(&disk,128,1,sector));
    assert(!editek_block_read(&disk,127,2,sector));
    assert(!editek_block_read(&disk,0,0,sector));
    assert(read_calls==1 && write_calls==1);

    uint8_t frame[14+20]={0};
    frame[12]=0x08; frame[13]=0x00;
    uint8_t *ip=frame+14;
    ip[0]=0x45; ip[2]=0; ip[3]=20; ip[8]=64; ip[9]=1;
    ip[12]=192; ip[13]=0; ip[14]=2; ip[15]=1;
    ip[16]=198; ip[17]=51; ip[18]=100; ip[19]=2;
    uint16_t sum=editek_net_checksum(ip,20);
    ip[10]=(uint8_t)(sum>>8); ip[11]=(uint8_t)sum;
    editek_ipv4_view_t view;
    assert(editek_net_parse_ipv4(frame,sizeof(frame),&view));
    assert(view.protocol==1 && view.payload_length==0);
    assert(view.source_address==0xC0000201u);
    ip[0]=0x65;
    assert(!editek_net_parse_ipv4(frame,sizeof(frame),&view));
    assert(!editek_net_parse_ipv4(frame,10,&view));

    assert(editek_app_count()>=6);
    assert(editek_app_find(EAPP_TERMINAL)!=0);
    assert(editek_app_find(EAPP_SYSTEM_MONITOR)!=0);
    assert(editek_app_find((editek_app_id_t)99)==0);
    assert(editek_app_at(editek_app_count())==0);

    char dst[8];
    assert(editek_safe_copy(dst,sizeof(dst),"EDITEK"));
    assert(strcmp(dst,"EDITEK")==0);
    assert(!editek_safe_copy(dst,sizeof(dst),"EDITEK OS"));
    assert(dst[0]==0);
    assert(editek_constant_time_equal("abc","abc",3));
    assert(!editek_constant_time_equal("abc","abd",3));
    char secret[]="sensitive";
    editek_secure_zero(secret,sizeof(secret));
    for(size_t i=0;i<sizeof(secret);++i) assert(secret[i]==0);
    puts("EDITEK platform, network, app-registry and safety tests passed");
    return 0;
}
