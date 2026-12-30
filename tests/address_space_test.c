#include "address_space.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define NP 256
#define USER_TOP 0x0000800000000000ULL
static uint8_t pages[NP][4096];
static int used[NP];
static uint64_t active_root;
static int allocation_budget = -1;
static uint64_t alloc(void *c){
 (void)c;
 if(allocation_budget==0)return 0;
 if(allocation_budget>0)--allocation_budget;
 for(int i=1;i<NP;i++)if(!used[i]){used[i]=1;return (uint64_t)i*4096;}
 return 0;
}
static unsigned allocated_pages(void){
 unsigned count=0;
 for(int i=0;i<NP;i++)if(used[i])++count;
 return count;
}
static void release(void*c,uint64_t p){(void)c;assert(p%4096==0&&p/4096<NP);used[p/4096]=0;}
static void *map(void*c,uint64_t p){(void)c;if(p%4096||p/4096>=NP||!used[p/4096])return 0;return pages[p/4096];}
static void inv(void*c,uint64_t a){(void)c;(void)a;}
static int activate(void*c,uint64_t root){(void)c;active_root=root;return 1;}
int main(void){
 vmm_space_t kernel; uint64_t kr=alloc(0); assert(kr);
 assert(vmm_space_init(&kernel,kr,0,alloc,release,map,inv));
 /* A kernel mapping in the upper half must be inherited, supervisor-only. */
 uint64_t kp=alloc(0); assert(kp);
 assert(vmm_map_page(&kernel,0xffffffff80000000ULL,kp,VMM_PAGE_WRITABLE));
 editek_as_manager_t manager; editek_address_space_t a,b;
 assert(editek_as_manager_init(&manager,&kernel,activate,0));
 assert(editek_as_create(&manager,&a)); assert(editek_as_create(&manager,&b));
 uint64_t p=0,f=0;
 assert(editek_as_translate(&a,0xffffffff80000000ULL,&p,&f));
 assert((f&VMM_PAGE_USER)==0);
 assert(editek_as_map_owned(&a,0x400000,VMM_PAGE_WRITABLE|VMM_PAGE_USER));
 assert(editek_as_translate(&a,0x400000,&p,&f)&&(f&VMM_PAGE_USER));
 assert(!editek_as_translate(&b,0x400000,&p,&f));
 assert(!editek_as_map_owned(&a,0xffff800000000000ULL,VMM_PAGE_USER));
 assert(!editek_as_map_owned(&a,USER_TOP,VMM_PAGE_USER));
 unsigned before_invalid_maps=allocated_pages();
 assert(!editek_as_map_owned(&a,0x400001,VMM_PAGE_USER));
 assert(!editek_as_map_owned(&a,0x500000,VMM_PAGE_WRITABLE));
 assert(allocated_pages()==before_invalid_maps);
 assert(!editek_as_unmap_owned(&a,0x400001));
 assert(!editek_as_unmap_owned(&a,0xffff800000000000ULL));
 assert(!editek_as_unmap_owned(&a,USER_TOP));
 assert(allocated_pages()==before_invalid_maps);

 /* Fail each intermediate-table allocation and verify full rollback,
    including the data page allocated by editek_as_map_owned. */
 for(int budget=1;budget<=3;budget++){
  unsigned before=allocated_pages();
  uint64_t address=0xA00000ULL+(uint64_t)budget*4096ULL;
  allocation_budget=budget;
  assert(!editek_as_map_owned(&b,address,VMM_PAGE_WRITABLE|VMM_PAGE_USER));
  allocation_budget=-1;
  assert(allocated_pages()==before);
  assert(!editek_as_translate(&b,address,&p,&f));
 }
 assert(editek_as_activate(&a)&&active_root==a.vmm.root_physical);
 assert(!editek_as_destroy(&a)); /* active CR3 must not be reclaimed */
 assert(editek_as_activate_kernel(&manager));
 assert(editek_as_unmap_owned(&a,0x400000));
 assert(!editek_as_translate(&a,0x400000,&p,&f));
 assert(editek_as_map_owned(&a,0x800000,VMM_PAGE_USER));
 assert(editek_as_destroy(&a)); assert(editek_as_destroy(&b));
 assert(used[kp/4096]); /* shared kernel leaf was not freed */
 assert(used[kr/4096]); /* kernel root was not freed */
 puts("EDITEK ADDRESS SPACE TEST: PASS");
 return 0;
}
