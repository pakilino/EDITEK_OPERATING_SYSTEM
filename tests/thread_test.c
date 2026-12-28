#include "thread.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define PAGE_COUNT 512
static uint8_t pages[PAGE_COUNT][4096];
static int used[PAGE_COUNT];
static uint64_t alloc_page(void *ctx) {
    (void)ctx;
    for(unsigned i=1;i<PAGE_COUNT;i++) if(!used[i]) { used[i]=1; memset(pages[i],0,4096); return (uint64_t)i*4096; }
    return 0;
}
static void free_page(void *ctx,uint64_t p) {
    (void)ctx; unsigned i=(unsigned)(p/4096); assert(i<PAGE_COUNT&&used[i]); used[i]=0;
}
static void *phys_to_virt(void *ctx,uint64_t p) {
    (void)ctx; unsigned i=(unsigned)(p/4096); return i<PAGE_COUNT&&used[i]?pages[i]:0;
}
static void invalidate(void *ctx,uint64_t va) {(void)ctx;(void)va;}
static int activate(void *ctx,uint64_t root) {(void)ctx;return root!=0;}
static void worker(void *arg) {(void)arg;}
int main(void) {
    vmm_space_t kernel;
    assert(vmm_space_init(&kernel,alloc_page(0),0,alloc_page,free_page,phys_to_virt,invalidate));
    editek_as_manager_t spaces;
    assert(editek_as_manager_init(&spaces,&kernel,activate,0));
    editek_process_manager_t pm;
    assert(editek_process_manager_init(&pm,&spaces));
    editek_process_t *p=editek_process_create(&pm,0,"init");
    assert(p);
    editek_thread_manager_t tm;
    assert(editek_thread_manager_init(&tm,&pm));
    editek_thread_t *t=editek_thread_create(&tm,p->pid,"main",worker,(void *)7);
    assert(t && t->tid==1 && t->state==EDI_THREAD_READY);
    assert(t->owner==p && t->owner_pid==p->pid);
    assert(t->kernel_stack_physical && t->kernel_stack_top-t->kernel_stack_base==4096);
    assert(t->address_space_root==p->address_space.vmm.root_physical);
    assert(t->entry==worker && t->argument==(void *)7);
    assert(t->saved_rsp==0);
    assert(((uintptr_t)t->fpu_state.bytes & 15u) == 0u);
    assert(t->fpu_state.bytes[0] == 0x7Fu && t->fpu_state.bytes[1] == 0x03u);
    assert(t->fpu_state.bytes[24] == 0x80u && t->fpu_state.bytes[25] == 0x1Fu);
    assert(!editek_thread_prepare_context(t,0));
    assert(editek_thread_prepare_context(t,(uintptr_t)worker));
    uint64_t *initial=(uint64_t *)(uintptr_t)t->saved_rsp;
    for(unsigned i=0;i<6;i++) assert(initial[i]==0);
    assert(initial[6]==(uint64_t)(uintptr_t)worker);
    assert((t->saved_rsp&15u)==0);
    assert(editek_thread_count(&tm)==1 && editek_thread_find(&tm,1)==t);
    assert(!editek_thread_set_ready(t));
    assert(editek_thread_set_running(t));
    assert(!editek_thread_set_running(t));
    assert(editek_thread_set_blocked(t));
    assert(editek_thread_set_ready(t));
    assert(editek_process_request_exit(p, -1));
    assert(!editek_thread_create(&tm, p->pid, "late", worker, 0));
    assert(editek_thread_exit(t,42) && t->exit_code==42);
    assert(!editek_thread_set_running(t));
    assert(!editek_thread_reap(&tm,999));
    assert(editek_thread_reap(&tm,1));
    assert(!editek_thread_find(&tm,1) && editek_thread_count(&tm)==0);
    assert(editek_process_exit(p,0));
    assert(!editek_thread_create(&tm,p->pid,"late",worker,0));
    assert(editek_process_reap(&pm,p->pid));
    puts("thread manager tests passed");
    return 0;
}
