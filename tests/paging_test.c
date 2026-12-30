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
static void test_failed_map_rolls_back_allocations(void) {
 M m={0};
 for(int i=0;i<N;i++)m.p[i]=0x200000+(uint64_t)i*4096;
 m.used[0]=1;
 for(int i=2;i<N;i++)m.used[i]=1; /* Allow one intermediate table, then force failure. */

 vmm_space_t s;
 assert(vmm_space_init(&s,m.p[0],&m,a,f,v,inv));
 assert(!vmm_map_page(&s,0x0000400000000000ULL,0x300000,VMM_PAGE_WRITABLE));
 assert(!m.used[1]); /* The partially created table must be detached and freed. */
 assert(m.inv==0);
}

static void test_mmio_range_mapping(void) {
 M m={0};
 for(int i=0;i<N;i++)m.p[i]=0x300000+(uint64_t)i*4096;
 m.used[0]=1;
 vmm_space_t s;
 assert(vmm_space_init(&s,m.p[0],&m,a,f,v,inv));
 vmm_set_nx_enabled(1);
 const uint64_t va=0xffffc00000000000ULL;
 const uint64_t pa=0xfebf0000ULL;
 assert(vmm_map_mmio_range(&s,va,pa,0x1100));
 uint64_t out=0,flags=0;
 assert(vmm_translate(&s,va,&out,&flags) && out==pa);
 assert((flags&VMM_PAGE_WRITABLE) &&
        (flags&VMM_PAGE_WRITE_THROUGH) &&
        (flags&VMM_PAGE_CACHE_DISABLE) &&
        (flags&VMM_PAGE_NO_EXEC));
 assert(vmm_translate(&s,va+0x1000,&out,&flags) && out==pa+0x1000);
 assert((flags&VMM_PAGE_CACHE_DISABLE) && (flags&VMM_PAGE_NO_EXEC));
 assert(!vmm_map_mmio_range(&s,va,pa,0x1000)); /* Existing mapping. */
 assert(!vmm_map_mmio_range(&s,va+1,pa,0x1000));
 assert(!vmm_map_mmio_range(&s,va,pa+1,0x1000));
 assert(!vmm_map_mmio_range(&s,va,pa,0));
 assert(!vmm_map_mmio_range(&s,0x0000800000000000ULL,pa,0x1000));
 assert(!vmm_map_mmio_range(&s,0xfffffffffffff000ULL,pa,0x2000));
 assert(!vmm_map_mmio_range(&s,va,0x000ffffffffff000ULL,0x2000));
 assert(!vmm_map_mmio_range(&s,va,pa,UINT64_MAX));

 /* A collision on the second page must roll back only the first page. */
 M collision={0};
 for(int i=0;i<N;i++)collision.p[i]=0x400000+(uint64_t)i*4096;
 collision.used[0]=1;
 vmm_space_t cs;
 assert(vmm_space_init(&cs,collision.p[0],&collision,a,f,v,inv));
 const uint64_t cva=0xffffc10000000000ULL;
 assert(vmm_map_page(&cs,cva+0x1000,0xfee00000,VMM_PAGE_WRITABLE));
 assert(!vmm_map_mmio_range(&cs,cva,0xfed00000,0x2000));
 assert(!vmm_translate(&cs,cva,&out,&flags));
 assert(vmm_translate(&cs,cva+0x1000,&out,&flags) && out==0xfee00000);
}

int main(void){
 test_failed_map_rolls_back_allocations();
 test_mmio_range_mapping();
 M m={0};for(int i=0;i<N;i++)m.p[i]=0x100000+(uint64_t)i*4096;m.used[0]=1;
 vmm_space_t s;
 assert(!vmm_space_init(&s,0,&m,a,f,v,inv));
 assert(!vmm_space_init(&s,m.p[0]+1,&m,a,f,v,inv));
 assert(!vmm_space_init(&s,0x0010000000000000ULL,&m,a,f,v,inv));
 assert(!vmm_space_init(&s,m.p[0],&m,0,f,v,inv));
 assert(!vmm_space_init(&s,m.p[0],&m,a,f,0,inv));
 assert(vmm_space_init(&s,m.p[0],&m,a,f,v,inv));
 uint64_t va=0xffff900012345000ULL,pa=0x23456000ULL,o=0,fl=0;
 vmm_set_nx_enabled(0);
 assert(vmm_map_page(&s,va,pa,VMM_PAGE_WRITABLE));
 assert(vmm_translate(&s,va+0x123,&o,&fl));assert(o==pa+0x123&&(fl&VMM_PAGE_WRITABLE)&&!(fl&VMM_PAGE_USER));
 assert(!vmm_map_page(&s,va+4096,pa,VMM_PAGE_NO_EXEC));
 assert(!vmm_map_page(&s,va,pa,0));
 assert(!vmm_map_page(&s,va,pa,VMM_PAGE_WRITABLE));
 assert(!vmm_map_page(&s,va,0x0010000000000000ULL,VMM_PAGE_WRITABLE));
 assert(!vmm_map_page(&s,va,pa,1ULL<<9));
 assert(!vmm_unmap_page(&s,va+1));
 assert(!vmm_map_page(&s,0x0000800000000000ULL,pa,0));
 assert(!vmm_map_page(&s,0xffff7ffffffff000ULL,pa,0));
 assert(!vmm_map_page(&s,va+1,pa,0));
 assert(vmm_unmap_page(&s,va));
 assert(!vmm_translate(&s,va,&o,&fl));
 assert(!vmm_unmap_page(&s,0xfffffffffffff000ULL));
 assert(vmm_map_page(&s,0x00007ffffffff000ULL,pa,VMM_PAGE_WRITABLE));
 assert(vmm_translate(&s,0x00007ffffffff000ULL,&o,&fl));
 assert(o==pa);
 assert(vmm_unmap_page(&s,0x00007ffffffff000ULL));
 assert(vmm_map_page(&s,0xffff800000000000ULL,pa,VMM_PAGE_WRITABLE));
 assert(vmm_translate(&s,0xffff800000000000ULL,&o,&fl));
 assert(o==pa);
 assert(vmm_unmap_page(&s,0xffff800000000000ULL));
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
 assert(m.inv==10);
 puts("EDITEK VMM TEST: PASS");return 0;
}
