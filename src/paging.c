#include "paging.h"
#define MASK 0x000ffffffffff000ULL
#define HUGE (1ULL<<7)
#define NX VMM_PAGE_NO_EXEC
#define ALLOWED (VMM_PAGE_WRITABLE|VMM_PAGE_USER|VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXEC)
static int nx_active;
void vmm_set_nx_enabled(int enabled){nx_active=enabled!=0;}
int vmm_nx_enabled(void){return nx_active;}
static int canon(uint64_t a){uint64_t u=a>>48;return ((a&(1ULL<<47))==0)?u==0:u==0xffff;}
static uint64_t*tab(vmm_space_t*s,uint64_t p){return (uint64_t*)s->phys_to_virt(s->context,p);}
static uint64_t*child(vmm_space_t*s,uint64_t*t,unsigned i,uint64_t f){
 uint64_t e=t[i];if(!(e&VMM_PAGE_PRESENT)){uint64_t p=s->alloc_page(s->context);if(!p||(p&4095)||(p&~MASK)){if(p)s->free_page(s->context,p);return 0;}uint64_t*n=tab(s,p);if(!n){s->free_page(s->context,p);return 0;}for(unsigned j=0;j<512;j++)n[j]=0;t[i]=(p&MASK)|3|(f&VMM_PAGE_USER);return n;}
 if(e&HUGE)return 0;uint64_t required=f&(VMM_PAGE_WRITABLE|VMM_PAGE_USER);uint64_t missing=required&~e;if(missing){t[i]=e|missing;e|=missing;}return tab(s,e&MASK);}
int vmm_space_init(vmm_space_t*s,uint64_t r,void*c,vmm_alloc_page_fn a,vmm_free_page_fn f,vmm_phys_to_virt_fn v,vmm_invalidate_fn inv){if(!s||!r||(r&4095)||(r&~MASK)||!a||!f||!v||!v(c,r))return 0;s->root_physical=r;s->context=c;s->alloc_page=a;s->free_page=f;s->phys_to_virt=v;s->invalidate=inv;return 1;}
int vmm_map_page(vmm_space_t*s,uint64_t va,uint64_t pa,uint64_t f){if(!s||!canon(va)||(va&4095)||(pa&4095)||(pa&~MASK)||(f&~ALLOWED)||((f&NX)&&!nx_active))return 0;uint64_t*t=tab(s,s->root_physical);if(!t)return 0;unsigned a=(va>>39)&511,b=(va>>30)&511,c=(va>>21)&511,d=(va>>12)&511;t=child(s,t,a,f);if(!t)return 0;t=child(s,t,b,f);if(!t)return 0;t=child(s,t,c,f);if(!t||(t[d]&1))return 0;t[d]=(pa&MASK)|1|f;if(s->invalidate)s->invalidate(s->context,va);return 1;}
int vmm_unmap_page(vmm_space_t*s,uint64_t va){if(!s||!canon(va)||(va&4095))return 0;uint64_t*t=tab(s,s->root_physical);if(!t)return 0;unsigned x[4]={(va>>39)&511,(va>>30)&511,(va>>21)&511,(va>>12)&511};for(unsigned l=0;l<3;l++){uint64_t e=t[x[l]];if(!(e&1)||(e&HUGE))return 0;t=tab(s,e&MASK);if(!t)return 0;}if(!(t[x[3]]&1))return 0;t[x[3]]=0;if(s->invalidate)s->invalidate(s->context,va);return 1;}
int vmm_translate(vmm_space_t*s,uint64_t va,uint64_t*pa,uint64_t*f){if(!s||!canon(va))return 0;uint64_t*t=tab(s,s->root_physical);if(!t)return 0;unsigned x[4]={(va>>39)&511,(va>>30)&511,(va>>21)&511,(va>>12)&511};uint64_t eff=6;int no_exec=0;for(unsigned l=0;l<4;l++){uint64_t e=t[x[l]];if(!(e&1))return 0;eff&=e|~6ULL;if(e&NX)no_exec=1;if(l<3){if(e&HUGE)return 0;t=tab(s,e&MASK);if(!t)return 0;}else{if(pa)*pa=(e&MASK)|(va&4095);if(f)*f=(eff&6)|(t[x[3]]&(VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE))|(no_exec?NX:0);return 1;}}return 0;}
