#include "acpi.h"
static void bytes_zero(void *p,size_t n){uint8_t*b=p;for(size_t i=0;i<n;i++)b[i]=0;}
static int bytes_equal(const void*a,const void*b,size_t n){const uint8_t*x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return 0;return 1;}
#define MAX_TABLE (1024u*1024u)
typedef struct __attribute__((packed)){char sig[4];uint32_t len;uint8_t rev,check;uint8_t rest[26];}sdt_t;
static uint32_t u32(const uint8_t*p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t u64(const uint8_t*p){return (uint64_t)u32(p)|(uint64_t)u32(p+4)<<32;}
static int sum(const uint8_t*p,size_t n){uint8_t s=0;for(size_t i=0;i<n;i++)s=(uint8_t)(s+p[i]);return s==0;}
static const sdt_t*get(edi_acpi_map_fn m,void*x,uint64_t pa,const char*sig){const sdt_t*t=m(x,pa,sizeof(sdt_t));if(!t||t->len<sizeof(*t)||t->len>MAX_TABLE)return 0;t=m(x,pa,t->len);return t&&bytes_equal(t->sig,sig,4)&&sum((const uint8_t*)t,t->len)?t:0;}
int edi_acpi_discover(const void*vp,edi_acpi_map_fn map,void*ctx,edi_acpi_info_t*out){
 if(!vp||!map||!out)return 0;bytes_zero(out,sizeof(*out));const uint8_t*r=vp;
 if(!bytes_equal(r,"RSD PTR ",8)||!sum(r,20))return 0;uint64_t root=u32(r+16);int wide=0;
 if(r[15]>=2){uint32_t n=u32(r+20);if(n<36||n>4096||!sum(r,n))return 0;if(u64(r+24)){root=u64(r+24);wide=1;}}
 const sdt_t*rt=get(map,ctx,root,wide?"XSDT":"RSDT");if(!rt)return 0;out->used_xsdt=wide;
 size_t w=wide?8:4,bytes=rt->len-sizeof(*rt);if(bytes%w)return 0;const uint8_t*e=(const uint8_t*)rt+sizeof(*rt);
 for(size_t i=0;i<bytes/w;i++){uint64_t pa=wide?u64(e+i*w):u32(e+i*w);const sdt_t*t=get(map,ctx,pa,"FACP");if(t){out->has_fadt=1;continue;}t=get(map,ctx,pa,"APIC");if(!t)continue;if(t->len<sizeof(*t)+8)return 0;const uint8_t*p=(const uint8_t*)t+sizeof(*t);out->local_apic_address=u32(p);out->lapic_flags=u32(p+4);size_t o=sizeof(*t)+8;
 while(o<t->len){if(t->len-o<2)return 0;const uint8_t*q=(const uint8_t*)t+o;uint8_t n=q[1];if(n<2||n>t->len-o)return 0;
 if(q[0]==0&&n>=8&&(u32(q+4)&1)&&out->cpu_count<EDI_ACPI_MAX_CPUS)out->cpu_apic_ids[out->cpu_count++]=q[3];
 else if(q[0]==1&&n>=12&&out->ioapic_count<EDI_ACPI_MAX_IOAPICS){size_t z=out->ioapic_count++;out->ioapics[z].id=q[2];out->ioapics[z].address=u32(q+4);out->ioapics[z].gsi_base=u32(q+8);}
 else if(q[0]==2&&n>=10&&out->override_count<EDI_ACPI_MAX_OVERRIDES){size_t z=out->override_count++;out->overrides[z].bus=q[2];out->overrides[z].source=q[3];out->overrides[z].gsi=u32(q+4);out->overrides[z].flags=(uint16_t)q[8]|(uint16_t)q[9]<<8;}
 else if(q[0]==5&&n>=12)out->local_apic_address=u64(q+4);o+=n;}out->has_madt=1;}
 return out->has_madt;
}