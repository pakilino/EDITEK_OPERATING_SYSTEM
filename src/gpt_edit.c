#include "gpt_edit.h"
#include <stdint.h>

#define GPT_ENTRIES 128u
#define GPT_ENTRY_SIZE 128u
#define GPT_ARRAY_SECTORS 32u
#define GPT_ARRAY_BYTES (GPT_ENTRIES * GPT_ENTRY_SIZE)
#define GPT_HEADER_BYTES 92u

static uint8_t entries[GPT_ARRAY_BYTES] __attribute__((aligned(2)));
static uint8_t old_entries[GPT_ARRAY_BYTES] __attribute__((aligned(2)));
static uint8_t verify_entries[GPT_ARRAY_BYTES] __attribute__((aligned(2)));
static uint8_t old_mbr[512] __attribute__((aligned(2)));
static uint8_t old_ph[512] __attribute__((aligned(2)));
static uint8_t old_bh[512] __attribute__((aligned(2)));
static uint8_t ph[512] __attribute__((aligned(2)));
static uint8_t bh[512] __attribute__((aligned(2)));

static uint32_t rd32(const uint8_t*p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static uint64_t rd64(const uint8_t*p){return rd32(p)|((uint64_t)rd32(p+4)<<32);}
static void wr32(uint8_t*p,uint32_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);}
static void wr64(uint8_t*p,uint64_t v){wr32(p,(uint32_t)v);wr32(p+4,(uint32_t)(v>>32));}
static uint32_t crc32(const uint8_t*p,size_t n){uint32_t c=~0u;for(size_t i=0;i<n;i++){c^=p[i];for(unsigned b=0;b<8;b++)c=(c>>1)^(0xEDB88320u&(uint32_t)-(int32_t)(c&1u));}return ~c;}
static void copy(uint8_t*d,const uint8_t*s,size_t n){for(size_t i=0;i<n;i++)d[i]=s[i];}
static void zero(uint8_t*d,size_t n){for(size_t i=0;i<n;i++)d[i]=0;}
static int eq(const uint8_t*a,const uint8_t*b,size_t n){for(size_t i=0;i<n;i++)if(a[i]!=b[i])return 0;return 1;}
static int nonzero(const uint8_t*p){uint8_t v=0;for(size_t i=0;i<16;i++)v|=p[i];return v!=0;}
static int read_eq(block_device_t*d,uint64_t l,const uint8_t*x){uint8_t b[512] __attribute__((aligned(2)));return blockdev_read(d,l,1,b)&&eq(b,x,512);}
static int restore(block_device_t*d,uint64_t backup_entries,uint64_t last){
 int ok=1;
 if(!blockdev_write(d,backup_entries,GPT_ARRAY_SECTORS,old_entries))ok=0;
 if(!blockdev_write(d,last,1,old_bh))ok=0;
 if(!blockdev_flush(d))ok=0;
 if(!blockdev_write(d,2,GPT_ARRAY_SECTORS,old_entries))ok=0;
 if(!blockdev_write(d,1,1,old_ph))ok=0;
 if(!blockdev_flush(d))ok=0;
 if(!blockdev_write(d,0,1,old_mbr))ok=0;
 if(!blockdev_flush(d))ok=0;
 if(!read_eq(d,0,old_mbr)||!read_eq(d,1,old_ph)||!read_eq(d,last,old_bh))ok=0;
 if(!blockdev_read(d,2,GPT_ARRAY_SECTORS,verify_entries)||!eq(verify_entries,old_entries,sizeof(old_entries)))ok=0;
 if(!blockdev_read(d,backup_entries,GPT_ARRAY_SECTORS,verify_entries)||!eq(verify_entries,old_entries,sizeof(old_entries)))ok=0;
 return ok;
}
static int transact(block_device_t*d){
 uint64_t last=d->sector_count-1u, back_entries=last-GPT_ARRAY_SECTORS;
 uint32_t ec=crc32(entries,sizeof(entries));
 copy(ph,old_ph,512);copy(bh,old_bh,512);
 wr32(ph+16,0);wr32(ph+88,ec);wr32(ph+16,crc32(ph,GPT_HEADER_BYTES));
 wr32(bh+16,0);wr32(bh+88,ec);wr32(bh+16,crc32(bh,GPT_HEADER_BYTES));
 if(!blockdev_write(d,back_entries,GPT_ARRAY_SECTORS,entries)||
    !blockdev_write(d,last,1,bh)||!blockdev_flush(d)||
    !blockdev_write(d,2,GPT_ARRAY_SECTORS,entries)||
    !blockdev_write(d,1,1,ph)||!blockdev_flush(d))goto fail;
 if(!blockdev_read(d,2,GPT_ARRAY_SECTORS,verify_entries)||!eq(entries,verify_entries,sizeof(entries))||
    !blockdev_read(d,back_entries,GPT_ARRAY_SECTORS,verify_entries)||!eq(entries,verify_entries,sizeof(entries))||
    !read_eq(d,1,ph)||!read_eq(d,last,bh))goto fail;
 return 1;
fail:return restore(d,back_entries,last)?0:-1;
}
static int load_gpt(block_device_t*d,uint64_t*first,uint64_t*last){
 uint8_t sig[8]={'E','F','I',' ','P','A','R','T'};
 if(!d||!d->read||!d->write||!d->flush||d->sector_count<68u||
    !blockdev_read(d,0,1,old_mbr)||old_mbr[510]!=0x55||old_mbr[511]!=0xAA||
    !blockdev_read(d,1,1,old_ph)||!eq(old_ph,sig,8)||
    rd32(old_ph+12)!=GPT_HEADER_BYTES)return 0;
 uint32_t hsz=rd32(old_ph+12),hcrc=rd32(old_ph+16);wr32(old_ph+16,0);
 if (crc32(old_ph, hsz) != hcrc) return 0;
 wr32(old_ph + 16, hcrc);
 uint64_t disk_last=d->sector_count-1u;
 if(rd64(old_ph+24)!=1||rd64(old_ph+32)!=disk_last||
    rd64(old_ph+72)!=2||rd32(old_ph+80)!=GPT_ENTRIES||
    rd32(old_ph+84)!=GPT_ENTRY_SIZE)return 0;
 *first=rd64(old_ph+40);*last=rd64(old_ph+48);
 if(*first<34||*last>=disk_last-GPT_ARRAY_SECTORS||*first>*last)return 0;
 if(!blockdev_read(d,2,GPT_ARRAY_SECTORS,old_entries)||
    crc32(old_entries,sizeof(old_entries))!=rd32(old_ph+88)||
    !blockdev_read(d,disk_last,1,old_bh)||!eq(old_bh,sig,8)||
    rd64(old_bh+24)!=disk_last||rd64(old_bh+32)!=1||
    rd64(old_bh+72)!=disk_last-GPT_ARRAY_SECTORS||
    rd32(old_bh+12)!=GPT_HEADER_BYTES||
    rd64(old_bh+40)!=*first||rd64(old_bh+48)!=*last||
    !eq(old_bh+56,old_ph+56,16)||
    rd32(old_bh+88)!=rd32(old_ph+88))return 0;
 uint32_t backup_hsz=rd32(old_bh+12), backup_crc=rd32(old_bh+16);
 wr32(old_bh+16,0);
 if(crc32(old_bh,backup_hsz)!=backup_crc)return 0;
 wr32(old_bh+16,backup_crc);
 if(!blockdev_read(d,disk_last-GPT_ARRAY_SECTORS,GPT_ARRAY_SECTORS,verify_entries)||
    !eq(verify_entries,old_entries,sizeof(old_entries)))return 0;
 copy(entries,old_entries,sizeof(entries));
 return 1;
}
int editek_gpt_create_partition(block_device_t*d,const uint8_t type[16],const uint8_t unique[16],uint64_t start,uint64_t count,const char*name){
 uint64_t first,last;if(!type||!unique||!name||!nonzero(type)||!nonzero(unique)||!count||!load_gpt(d,&first,&last)||start<first||count-1>UINT64_MAX-start||start+count-1>last)return 0;
 size_t free_slot=GPT_ENTRIES;
 for(size_t i=0;i<GPT_ENTRIES;i++){uint8_t*e=entries+i*GPT_ENTRY_SIZE;int empty=!nonzero(e);if(empty){if(free_slot==GPT_ENTRIES)free_slot=i;continue;}
  uint64_t a=rd64(e+32),b=rd64(e+40);if(a>b||a<first||b>last||!(start+count-1<a||start>b))return 0;
  if(eq(e+16,unique,16))return 0;
 }
 if(free_slot==GPT_ENTRIES)return 0;
 uint8_t*e=entries+free_slot*GPT_ENTRY_SIZE;zero(e,GPT_ENTRY_SIZE);copy(e,type,16);copy(e+16,unique,16);wr64(e+32,start);wr64(e+40,start+count-1);
 for(size_t i=0;i<36&&name[i];i++){e[56+i*2]=(uint8_t)name[i];e[57+i*2]=0;}
 return transact(d);
}
/* index is the raw zero-based GPT entry slot, not the compacted UI row. */
int editek_gpt_delete_partition(block_device_t*d,size_t index){
 uint64_t first,last;if(index>=GPT_ENTRIES||!load_gpt(d,&first,&last))return 0;
 uint8_t*e=entries+index*GPT_ENTRY_SIZE;if(!nonzero(e))return 0;
 uint64_t a=rd64(e+32),b=rd64(e+40);if(a<first||b>last||a>b)return 0;
 zero(e,GPT_ENTRY_SIZE);return transact(d);
}
