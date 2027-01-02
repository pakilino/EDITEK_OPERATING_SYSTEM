#include "gpt_edit.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SECTORS 32768u
#define ARRAY_SECTORS 32u
#define ARRAY_BYTES (ARRAY_SECTORS * 512u)
static uint8_t disk_bytes[SECTORS][512] __attribute__((aligned(8)));
static int fail_next_write;
static int mem_read(block_device_t *d,uint64_t lba,uint32_t count,void *out){
 (void)d;if(!count||lba>=SECTORS||count>SECTORS-lba)return 0;
 memcpy(out,&disk_bytes[lba][0],(size_t)count*512u);return 1;
}
static int mem_write(block_device_t*d,uint64_t lba,uint32_t count,const void*in){
 (void)d;if(fail_next_write){fail_next_write=0;return 0;}
 if(!count||lba>=SECTORS||count>SECTORS-lba)return 0;
 memcpy(&disk_bytes[lba][0],in,(size_t)count*512u);return 1;
}
static int mem_flush(block_device_t*d){(void)d;return 1;}
static uint32_t crc32(const uint8_t*p,size_t n){uint32_t c=~0u;for(size_t i=0;i<n;i++){c^=p[i];for(unsigned b=0;b<8;b++)c=(c>>1)^(0xEDB88320u&(uint32_t)-(int32_t)(c&1u));}return ~c;}
static void p32(uint8_t*p,uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}
static void p64(uint8_t*p,uint64_t v){p32(p,(uint32_t)v);p32(p+4,(uint32_t)(v>>32));}
static void make_header(uint8_t*h,uint64_t here,uint64_t other,uint64_t entries_lba,uint32_t entries_crc){
 memset(h,0,512);memcpy(h,"EFI PART",8);p32(h+8,0x10000);p32(h+12,92);
 p64(h+24,here);p64(h+32,other);p64(h+40,34);p64(h+48,SECTORS-34);
 memset(h+56,0xA5,16);p64(h+72,entries_lba);p32(h+80,128);p32(h+84,128);p32(h+88,entries_crc);p32(h+16,crc32(h,92));
}
static void init_gpt(block_device_t*d){
 memset(disk_bytes,0,sizeof(disk_bytes));
 uint8_t *m=disk_bytes[0];m[510]=0x55;m[511]=0xAA;m[446+4]=0xEE;p32(m+446+8,1);p32(m+446+12,SECTORS-1);
 uint8_t *e=&disk_bytes[2][0];memset(e,0,ARRAY_BYTES);
 /* An existing unrelated partition in slot 0. */
 memset(e,0x11,16);memset(e+16,0x22,16);p64(e+32,2048);p64(e+40,4095);
 uint32_t ec=crc32(e,ARRAY_BYTES);
 memcpy(&disk_bytes[SECTORS-ARRAY_SECTORS-1][0],e,ARRAY_BYTES);
 make_header(disk_bytes[1],1,SECTORS-1,2,ec);
 make_header(disk_bytes[SECTORS-1],SECTORS-1,1,SECTORS-ARRAY_SECTORS-1,ec);
 *d=(block_device_t){.name="mock",.sector_count=SECTORS,.read=mem_read,.write=mem_write,.flush=mem_flush};
}
static int entry_used(size_t i){uint8_t v=0;for(size_t j=0;j<16;j++)v|=disk_bytes[2][i*128+j];return v!=0;}
static void test_create_preserves_existing(void){
 block_device_t d;init_gpt(&d);uint8_t type[16],id[16];memset(type,0x33,16);memset(id,0x44,16);
 assert(editek_gpt_create_partition(&d,type,id,8192,4096,"EDITEK TEST"));
 assert(entry_used(0)&&entry_used(1));
 assert(!memcmp(&disk_bytes[2][0],type,16)==0); /* slot zero remains unrelated */
 assert(disk_bytes[2][128+56]=='E');
 assert(!memcmp(&disk_bytes[2][128+16],id,16));
 assert(!memcmp(&disk_bytes[SECTORS-33][0],&disk_bytes[2][0],ARRAY_BYTES));
}
static void test_delete_only_requested_slot(void){
 block_device_t d;init_gpt(&d);uint8_t type[16],id[16];memset(type,0x33,16);memset(id,0x44,16);
 assert(editek_gpt_create_partition(&d,type,id,8192,4096,"EDITEK TEST"));
 assert(editek_gpt_delete_partition(&d,1));
 assert(entry_used(0)&&!entry_used(1));
}
static void test_write_failure_rolls_back(void){
 block_device_t d;init_gpt(&d);uint8_t before[ARRAY_BYTES];memcpy(before,&disk_bytes[2][0],ARRAY_BYTES);
 uint8_t type[16],id[16];memset(type,0x33,16);memset(id,0x44,16);
 fail_next_write=1;
 assert(editek_gpt_create_partition(&d,type,id,8192,4096,"EDITEK TEST")==0);
 assert(!memcmp(before,&disk_bytes[2][0],ARRAY_BYTES));
 assert(!memcmp(before,&disk_bytes[SECTORS-33][0],ARRAY_BYTES));
}
int main(void){
 test_create_preserves_existing();test_delete_only_requested_slot();test_write_failure_rolls_back();
 puts("EDITEK GPT EDIT TEST: PASS");return 0;
}
