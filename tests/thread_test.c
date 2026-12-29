#include "thread.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define PAGE_COUNT 512
static uint8_t pages[PAGE_COUNT][4096];
static int used[PAGE_COUNT];
static int fail_alloc;
static int fail_translate;
static uint64_t alloc_page(void *ctx) {
    (void)ctx;
    if (fail_alloc) return 0;
    for(unsigned i=1;i<PAGE_COUNT;i++) if(!used[i]) { used[i]=1; memset(pages[i],0,4096); return (uint64_t)i*4096; }
    return 0;
}
static void free_page(void *ctx,uint64_t p) {
    (void)ctx; unsigned i=(unsigned)(p/4096); assert(i<PAGE_COUNT&&used[i]); used[i]=0;
}
static void *phys_to_virt(void *ctx,uint64_t p) {
    (void)ctx;
    if (fail_translate) return 0; unsigned i=(unsigned)(p/4096); return i<PAGE_COUNT&&used[i]?pages[i]:0;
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
    unsigned pages_before_fail = 0;
    for (unsigned i = 0; i < PAGE_COUNT; ++i) pages_before_fail += (unsigned)used[i];
    fail_alloc = 1;
    assert(!editek_thread_create(&tm,p->pid,"alloc-failure",worker,0));
    fail_alloc = 0;
    assert(editek_thread_count(&tm) == 0 && tm.next_tid == 1);
    fail_translate = 1;
    assert(!editek_thread_create(&tm,p->pid,"map-failure",worker,0));
    fail_translate = 0;
    unsigned pages_after_fail = 0;
    for (unsigned i = 0; i < PAGE_COUNT; ++i) pages_after_fail += (unsigned)used[i];
    assert(pages_after_fail == pages_before_fail);
    assert(editek_thread_count(&tm) == 0 && tm.next_tid == 1);
    editek_thread_t *t=editek_thread_create(&tm,p->pid,"main",worker,(void *)7);
    assert(t && t->tid==1 && t->state==EDI_THREAD_READY);
    assert(t->owner==p && t->owner_pid==p->pid);
    assert(t->kernel_stack_physical && t->kernel_stack_top-t->kernel_stack_base==4096);
    assert(t->address_space_root==p->address_space.vmm.root_physical);
    assert(t->entry==worker && t->argument==(void *)7);
    assert(t->saved_rsp==0);
    assert(!editek_thread_prepare_context(t,0));
    uintptr_t valid_stack_top = t->kernel_stack_top;
    t->kernel_stack_top = valid_stack_top - 8u;
    assert(!editek_thread_prepare_context(t,(uintptr_t)worker));
    assert(t->saved_rsp == 0);
    t->kernel_stack_top = t->kernel_stack_base + 7u * sizeof(uint64_t);
    assert(!editek_thread_prepare_context(t,(uintptr_t)worker));
    assert(t->saved_rsp == 0);
    t->kernel_stack_top = valid_stack_top;
    assert(editek_thread_prepare_context(t,(uintptr_t)worker));
    uint64_t *initial=(uint64_t *)(uintptr_t)t->saved_rsp;
    for(unsigned i=0;i<6;i++) assert(initial[i]==0);
    assert(initial[6]==(uint64_t)(uintptr_t)worker);
    assert((t->saved_rsp&15u)==0);
    assert(editek_thread_count(&tm)==1 && editek_thread_find(&tm,1)==t);
    char long_name[EDI_THREAD_NAME_MAX + 8u];
    for (unsigned i = 0; i < sizeof(long_name) - 1u; ++i) long_name[i] = 'x';
    long_name[sizeof(long_name) - 1u] = 0;
    editek_thread_t *named = editek_thread_create(&tm,p->pid,long_name,worker,0);
    assert(named && named->name[EDI_THREAD_NAME_MAX] == 0);
    for (unsigned i = 0; i < EDI_THREAD_NAME_MAX; ++i) assert(named->name[i] == 'x');
    assert(editek_thread_exit(named,0));
    assert(editek_thread_reap(&tm,named->tid));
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

    /* The stopping process cannot own the later capacity-test threads. */
    uint32_t stopping_pid = p->pid;
    assert(editek_process_exit(p, 0));
    assert(editek_process_reap(&pm, stopping_pid));
    p = editek_process_create(&pm, 0, "capacity-owner");
    assert(p);

    /* Fill the fixed thread table, reject overflow, then verify slot reuse. */
    editek_thread_t *threads[EDI_THREAD_MAX];
    uint32_t tids[EDI_THREAD_MAX];
    for (unsigned i = 0; i < EDI_THREAD_MAX; ++i) {
        threads[i] = editek_thread_create(&tm, p->pid, "capacity-test", worker, 0);
        assert(threads[i]);
        tids[i] = threads[i]->tid;
        for (unsigned j = 0; j < i; ++j) assert(tids[i] != tids[j]);
    }
    assert(editek_thread_count(&tm) == EDI_THREAD_MAX);
    assert(!editek_thread_create(&tm, p->pid, "overflow", worker, 0));
    for (unsigned i = 0; i < EDI_THREAD_MAX; ++i) {
        assert(editek_thread_exit(threads[i], (int32_t)i));
        assert(editek_thread_reap(&tm, tids[i]));
    }
    assert(editek_thread_count(&tm) == 0);
    editek_thread_t *reused = editek_thread_create(&tm, p->pid, "reused", worker, 0);
    assert(reused && reused->tid > tids[EDI_THREAD_MAX - 1u]);
    assert(editek_thread_exit(reused, 0));
    assert(editek_thread_reap(&tm, reused->tid));

    assert(editek_process_exit(p,0));
    assert(!editek_thread_create(&tm,p->pid,"late",worker,0));
    assert(editek_process_reap(&pm,p->pid));

    /* Thread IDs must stop at UINT32_MAX rather than wrap and collide. */
    p = editek_process_create(&pm, 0, "tid-limit-owner");
    assert(p);
    tm.next_tid = UINT32_MAX;
    editek_thread_t *last_id =
        editek_thread_create(&tm, p->pid, "last-id", worker, 0);
    assert(last_id && last_id->tid == UINT32_MAX);
    assert(tm.next_tid == 0);
    assert(!editek_thread_create(&tm, p->pid, "wrapped-id", worker, 0));
    assert(editek_thread_exit(last_id, 0));
    assert(editek_thread_reap(&tm, UINT32_MAX));
    assert(editek_thread_count(&tm) == 0);
    assert(editek_process_exit(p, 0));
    assert(editek_process_reap(&pm, p->pid));

    puts("thread manager tests passed");
    return 0;
}
