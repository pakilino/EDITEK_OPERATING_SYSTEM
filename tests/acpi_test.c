#include "acpi.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint8_t r[36],x[52],a[88],f[36];
static void p32(uint8_t*p,uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}
static void p64(uint8_t*p,uint64_t v){p32(p,v);p32(p+4,v>>32);}
static void fix(uint8_t*p,size_t n){uint8_t s=0;for(size_t i=0;i<n;i++)s+=p[i];p[9]=(uint8_t)(p[9]-s);}
static void hdr(uint8_t*p,const char*s,size_t n){memcpy(p,s,4);p32(p+4,n);}
static const void*map(void*c,uint64_t p,size_t n){(void)c;if(p==0x1000&&n<=sizeof(x))return x;if(p==0x2000&&n<=sizeof(a))return a;if(p==0x3000&&n<=sizeof(f))return f;return 0;}
int main(void){hdr(x,"XSDT",sizeof(x));p64(x+36,0x2000);p64(x+44,0x3000);fix(x,sizeof(x));hdr(a,"APIC",86);p32(a+36,0xfee00000);p32(a+40,1);size_t o=44;a[o]=0;a[o+1]=8;a[o+3]=7;p32(a+o+4,1);o+=8;a[o]=1;a[o+1]=12;a[o+2]=2;p32(a+o+4,0xfec00000);o+=12;a[o]=1;a[o+1]=12;a[o+2]=3;p32(a+o+4,0xfec01000);p32(a+o+8,24);o+=12;a[o]=2;a[o+1]=10;a[o+3]=0;p32(a+o+4,2);fix(a,86);hdr(f,"FACP",sizeof(f));fix(f,sizeof(f));memcpy(r,"RSD PTR ",8);r[15]=2;p32(r+20,36);p64(r+24,0x1000);uint8_t s=0;for(int i=0;i<20;i++)s+=r[i];r[8]=(uint8_t)-s;s=0;for(int i=0;i<36;i++)s+=r[i];r[32]=(uint8_t)(r[32]-s);edi_acpi_info_t z;assert(edi_acpi_discover(r,map,0,&z));assert(z.used_xsdt&&z.has_fadt&&z.local_apic_address==0xfee00000);assert(z.cpu_count==1&&z.cpu_apic_ids[0]==7);assert(z.ioapic_count==2&&z.ioapics[0].address==0xfec00000&&z.ioapics[0].gsi_base==0);assert(z.ioapics[1].address==0xfec01000&&z.ioapics[1].gsi_base==24);assert(z.override_count==1&&z.overrides[0].bus==0&&z.overrides[0].source==0&&z.overrides[0].gsi==2);r[8]++;assert(!edi_acpi_discover(r,map,0,&z));puts("ACPI discovery tests passed");}