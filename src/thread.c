#include "thread.h"
#include <stddef.h>
#include <stdint.h>

static int thread_valid(const editek_thread_t *t) {
    return t && t->tid && t->state != EDI_THREAD_UNUSED;
}
static void thread_name_copy(char *dst, const char *src) {
    size_t i=0;
    for (; i<EDI_THREAD_NAME_MAX && src[i]; ++i) dst[i]=src[i];
    dst[i]=0;
}
int editek_thread_manager_init(editek_thread_manager_t *m, editek_process_manager_t *pm) {
    if (!m || !pm || !pm->initialized || !pm->address_spaces ||
        !pm->address_spaces->kernel.alloc_page ||
        !pm->address_spaces->kernel.free_page ||
        !pm->address_spaces->kernel.phys_to_virt) return 0;
    for (size_t i=0;i<EDI_THREAD_MAX;i++) {
        editek_thread_t *t=&m->threads[i];
        t->tid=0; t->owner_pid=0; t->owner=0; t->state=EDI_THREAD_UNUSED;
        t->exit_code=0; t->kernel_stack_physical=0;
        t->kernel_stack_base=0; t->kernel_stack_top=0;
        t->address_space_root=0; t->saved_rsp=0; t->interrupt_frame=0;
        t->entry=0; t->argument=0; t->name[0]=0;
    }
    m->processes=pm; m->next_tid=1; m->live_count=0; m->initialized=1;
    return 1;
}
editek_thread_t *editek_thread_create(editek_thread_manager_t *m,uint32_t pid,
                                      const char *name,void (*entry)(void *),void *arg) {
    if (!m || !m->initialized || !name || !name[0] || !entry || !m->next_tid) return 0;
    editek_process_t *p=editek_process_find(m->processes,pid);
    if (!p || p->state==EDI_PROCESS_EXITED || p->termination_requested) return 0;
    size_t slot;
    for (slot=0;slot<EDI_THREAD_MAX;slot++)
        if (m->threads[slot].state==EDI_THREAD_UNUSED) break;
    if (slot==EDI_THREAD_MAX) return 0;
    editek_thread_t *t=&m->threads[slot];
    editek_as_manager_t *am=m->processes->address_spaces;
    uint64_t physical=am->kernel.alloc_page(am->kernel.context);
    if (!physical || (physical&4095u)) {
        if (physical) am->kernel.free_page(am->kernel.context,physical);
        return 0;
    }
    uint8_t *stack=(uint8_t *)am->kernel.phys_to_virt(am->kernel.context,physical);
    if (!stack) { am->kernel.free_page(am->kernel.context,physical); return 0; }
    for (size_t i=0;i<EDI_THREAD_STACK_SIZE;i++) stack[i]=0;
    t->tid=m->next_tid++;
    t->owner_pid=p->pid; t->owner=p; t->state=EDI_THREAD_READY; t->exit_code=0;
    t->kernel_stack_physical=physical; t->kernel_stack_base=(uintptr_t)stack;
    t->kernel_stack_top=(uintptr_t)(stack+EDI_THREAD_STACK_SIZE);
    t->address_space_root=p->address_space.vmm.root_physical;
    t->saved_rsp=0; t->interrupt_frame=0;
    editek_fpu_state_init(&t->fpu_state);
    t->entry=entry; t->argument=arg;
    thread_name_copy(t->name,name); ++m->live_count;
    return t;
}
int editek_thread_prepare_context(editek_thread_t *t, uintptr_t bootstrap) {
    if (!thread_valid(t) || t->state != EDI_THREAD_READY || !bootstrap ||
        !t->kernel_stack_base || t->kernel_stack_top <= t->kernel_stack_base ||
        t->kernel_stack_top - t->kernel_stack_base < 8u * sizeof(uint64_t) ||
        (t->kernel_stack_top & 15u)) return 0;
    uint64_t *frame = (uint64_t *)(uintptr_t)(t->kernel_stack_top -
                                               8u * sizeof(uint64_t));
    /* Matches editek_context_switch: r15,r14,r13,r12,rbx,rbp,return RIP.
       After the return, RSP is 8 mod 16 as required by the x86-64 ABI. */
    for (size_t i = 0; i < 6; ++i) frame[i] = 0;
    frame[6] = (uint64_t)bootstrap;
    t->saved_rsp = (uint64_t)(uintptr_t)frame;
    return 1;
}
editek_thread_t *editek_thread_find(editek_thread_manager_t *m,uint32_t tid) {
    if (!m || !m->initialized || !tid) return 0;
    for (size_t i=0;i<EDI_THREAD_MAX;i++)
        if (m->threads[i].tid==tid && thread_valid(&m->threads[i])) return &m->threads[i];
    return 0;
}
int editek_thread_set_running(editek_thread_t *t) {
    if (!thread_valid(t) || t->state!=EDI_THREAD_READY) return 0;
    t->state=EDI_THREAD_RUNNING; return 1;
}
int editek_thread_set_blocked(editek_thread_t *t) {
    if (!thread_valid(t) || t->state!=EDI_THREAD_RUNNING) return 0;
    t->state=EDI_THREAD_BLOCKED; return 1;
}
int editek_thread_set_ready(editek_thread_t *t) {
    if (!thread_valid(t) || t->state!=EDI_THREAD_BLOCKED) return 0;
    t->state=EDI_THREAD_READY; return 1;
}
int editek_thread_exit(editek_thread_t *t,int32_t code) {
    if (!thread_valid(t) || t->state==EDI_THREAD_DEAD) return 0;
    t->exit_code=code; t->state=EDI_THREAD_DEAD; return 1;
}
int editek_thread_reap(editek_thread_manager_t *m,uint32_t tid) {
    editek_thread_t *t=editek_thread_find(m,tid);
    if (!t || t->state!=EDI_THREAD_DEAD) return 0;
    if (t->kernel_stack_physical)
        m->processes->address_spaces->kernel.free_page(
            m->processes->address_spaces->kernel.context,t->kernel_stack_physical);
    t->tid=0; t->owner_pid=0; t->owner=0; t->state=EDI_THREAD_UNUSED;
    t->exit_code=0; t->kernel_stack_physical=0; t->kernel_stack_base=0;
    t->kernel_stack_top=0; t->address_space_root=0; t->saved_rsp=0;
    t->interrupt_frame=0; t->entry=0; t->argument=0; t->name[0]=0;
    if (m->live_count) --m->live_count;
    return 1;
}
uint32_t editek_thread_count(const editek_thread_manager_t *m) {
    return m && m->initialized ? m->live_count : 0;
}
