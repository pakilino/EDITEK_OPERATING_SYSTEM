#include "paging.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define N 16
typedef struct{uint64_t p[N],t[N][512];int used[N];unsigned inv;}M;
static uint64_t a(void*x){M*m=x;for(int i=0;i<N;i++)if(!m->used[i]){m->used[i]=1;memset(m->t[i],0,4096);return m->p[i];}return 0;}
static void f(void*x,uint64_t p){M*m=x;for(int i=0;i<N;i++)if(m->p[i]==p)m->used[i]=0;}
static void*v(void*x,uint64_t p){M*m=x;for(int i=0;i<N;i++)if(m->p[i]==p)return m->t[i];return 0;}
static void inv(void*x,uint64_t p){(void)p;((M*)x)->inv++;}
int main(void){
 M m={0};for(int i=0;i<N;i++)m.p[i]=0x100000+(uint64_t)i*4096;m.used[0]=1;
 vmm_space_t s;assert(vmm_space_init(&s,m.p[0],&m,a,f,v,inv));
 uint64_t va=0xffff900012345000ULL,pa=0x23456000ULL,o=0,fl=0;
 vmm_set_nx_enabled(0);
 assert(vmm_map_page(&s,va,pa,VMM_PAGE_WRITABLE));
 assert(vmm_translate(&s,va+0x123,&o,&fl));assert(o==pa+0x123&&(fl&VMM_PAGE_WRITABLE)&&!(fl&VMM_PAGE_USER));
 assert(!vmm_map_page(&s,va+4096,pa,VMM_PAGE_NO_EXEC));
 assert(!vmm_map_page(&s,va,pa,0));
 assert(!vmm_map_page(&s,0x0000800000000000ULL,pa,0));
 assert(!vmm_map_page(&s,va+1,pa,0));
 assert(vmm_unmap_page(&s,va));
 assert(!vmm_translate(&s,va,&o,&fl));
 vmm_set_nx_enabled(1);
 assert(vmm_map_page(&s,va,pa,VMM_PAGE_NO_EXEC|VMM_PAGE_USER));
 assert(vmm_translate(&s,va,&o,&fl));assert((fl&VMM_PAGE_NO_EXEC)&&(fl&VMM_PAGE_USER));
 assert(vmm_unmap_page(&s,va));
 assert(!vmm_translate(&s,va,&o,&fl));
 assert(vmm_map_page(&s,va,pa,VMM_PAGE_WRITABLE|VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE));
 assert(vmm_translate(&s,va,&o,&fl));
 assert((fl&VMM_PAGE_WRITE_THROUGH)&&(fl&VMM_PAGE_CACHE_DISABLE));
 assert(vmm_unmap_page(&s,va));
 assert(!vmm_unmap_page(&s,va));
 assert(m.inv==4);
 puts("EDITEK VMM TEST: PASS");return 0;
}
