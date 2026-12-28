#include "scheduler.h"
#include "memory.h"
#include "thread.h"
#include "gdt.h"
#include "sync.h"
#include "fpu.h"
#include <stddef.h>
#include <stdint.h>

#define SCHEDULER_MAX_TASKS 8
#define TASK_STACK_SIZE 4096u

typedef enum { TASK_UNUSED=0, TASK_READY, TASK_RUNNING, TASK_DEAD } task_state_t;
typedef struct {
    uint64_t *stack_pointer;
    uint64_t *interrupt_frame;
    uint64_t stack_physical;
    editek_task_entry_t entry;
    void *argument;
    editek_fpu_state_t fpu_state;
    task_state_t state;
} task_t;

static task_t tasks[SCHEDULER_MAX_TASKS];
static int current_task=-1;
static uint64_t *bootstrap_stack_pointer;
static uint32_t created_tasks;
static volatile int preemptive_active;
static editek_thread_manager_t *managed_threads;
static editek_thread_t *managed_current;
static editek_thread_t *managed_pending_reap;
static uint64_t *managed_bootstrap_rsp;
static editek_fpu_state_t bootstrap_fpu_state;
static int managed_switch_failed;
static unsigned managed_cursor;
static unsigned task_cursor;

extern void editek_context_switch(uint64_t **old_stack, uint64_t *new_stack,
                                  void *old_fpu_state,
                                  const void *new_fpu_state);
static void scheduler_context_switch(uint64_t **old_stack,
                                     uint64_t *new_stack,
                                     editek_fpu_state_t *old_fpu,
                                     const editek_fpu_state_t *new_fpu) {
    editek_context_switch(old_stack, new_stack,
                          old_fpu->bytes, new_fpu->bytes);
}
extern void *memset(void *destination,int value,size_t count);
static void scheduler_yield_managed(void);
static void managed_reap_pending(void);
static void scheduler_yield_managed_internal(int reap_dead);

static uint16_t kernel_cs(void) {
    uint16_t value;
    __asm__ volatile("mov %%cs,%0":"=r"(value));
    return value;
}

static void managed_thread_bootstrap(void) {
    if(preemptive_active) __asm__ volatile("sti" ::: "memory");
    editek_thread_t *thread=managed_current;
    if(!thread || !thread->entry) for(;;) __asm__ volatile("cli; hlt");
    thread->entry(thread->argument);
    (void)editek_thread_exit(thread,0);
    managed_pending_reap=thread;
    scheduler_yield();
    for(;;) __asm__ volatile("cli; hlt");
}

int scheduler_bind_thread_manager(editek_thread_manager_t *manager) {
    if(!manager || !manager->initialized || current_task!=-1 ||
       managed_current) return 0;
    if(managed_threads) return managed_threads == manager;
    managed_threads=manager;
    managed_cursor=0;
    return 1;
}

int scheduler_enable_preemption(void) {
    if (!managed_threads || !managed_threads->initialized) return 0;
    if (preemptive_active) return 1;
    for (unsigned i = 0; i < EDI_THREAD_MAX; ++i) {
        editek_thread_t *thread = &managed_threads->threads[i];
        if (thread->state == EDI_THREAD_READY && thread->saved_rsp) {
            preemptive_active = 1;
            return 1;
        }
    }
    return 0;
}

uint32_t scheduler_reap_exited_processes(void) {
    if (!managed_threads || !managed_threads->initialized ||
        !managed_threads->processes) return 0;
    managed_reap_pending();
    editek_process_manager_t *processes = managed_threads->processes;
    uint32_t reaped = 0;
    for (unsigned i = 0; i < EDI_PROCESS_MAX; ++i) {
        editek_process_t *process = &processes->processes[i];
        if (process->state != EDI_PROCESS_EXITED) continue;
        int has_threads = 0;
        for (unsigned j = 0; j < EDI_THREAD_MAX; ++j) {
            editek_thread_t *thread = &managed_threads->threads[j];
            if (thread->owner == process &&
                thread->state != EDI_THREAD_UNUSED) {
                has_threads = 1;
                break;
            }
        }
        if (!has_threads &&
            editek_process_reap(processes, process->pid))
            ++reaped;
    }
    return reaped;
}

editek_thread_t *scheduler_create_thread(uint32_t pid,const char *name,
                                         editek_task_entry_t entry,void *argument) {
    if(!managed_threads || !entry) return 0;
    editek_thread_t *thread=editek_thread_create(managed_threads,pid,name,entry,argument);
    if(!thread) return 0;
    if(!editek_thread_prepare_context(thread,(uintptr_t)managed_thread_bootstrap)) {
        (void)editek_thread_exit(thread,-1);
        (void)editek_thread_reap(managed_threads,thread->tid);
        return 0;
    }
    editek_process_t *owner=thread->owner;
    if(owner && owner->state==EDI_PROCESS_CREATED)
        (void)editek_process_set_ready(owner);
    return thread;
}

static void managed_reap_pending(void) {
    if(!managed_threads) return;
    for(unsigned i=0;i<EDI_THREAD_MAX;i++) {
        editek_thread_t *thread=&managed_threads->threads[i];
        if(thread->state==EDI_THREAD_DEAD && thread!=managed_current)
            (void)editek_thread_reap(managed_threads,thread->tid);
    }
    managed_pending_reap=0;
}
static int managed_has_blocked_thread(void) {
    if(!managed_threads) return 0;
    for(unsigned i=0;i<EDI_THREAD_MAX;i++)
        if(managed_threads->threads[i].state==EDI_THREAD_BLOCKED) return 1;
    return 0;
}

static int managed_has_running_thread(editek_process_t *process) {
    if(!managed_threads || !process) return 0;
    for(unsigned i=0;i<EDI_THREAD_MAX;i++) {
        editek_thread_t *t=&managed_threads->threads[i];
        if(t->owner==process && t->state==EDI_THREAD_RUNNING) return 1;
    }
    return 0;
}

int scheduler_block_current(void) {
    if(!managed_threads || !managed_current ||
       managed_current->state!=EDI_THREAD_RUNNING) return 0;
    if(!editek_thread_set_blocked(managed_current)) return 0;
    managed_switch_failed = 0;
    scheduler_yield_managed();
    return !managed_switch_failed && managed_current &&
           managed_current->state==EDI_THREAD_RUNNING;
}

int scheduler_block_current_unlock(editek_spinlock_t *lock) {
    if (!lock || !managed_threads || !managed_current || managed_current->state != EDI_THREAD_RUNNING) return 0;
    if (!editek_thread_set_blocked(managed_current)) return 0;
    editek_spinlock_unlock(lock);
    managed_switch_failed = 0;
    scheduler_yield_managed();
    return !managed_switch_failed && managed_current &&
           managed_current->state == EDI_THREAD_RUNNING;
}

int scheduler_wake_thread(uint32_t tid) {
    if(!managed_threads || !tid) return 0;
    editek_thread_t *thread=editek_thread_find(managed_threads,tid);
    if(!thread || thread->state!=EDI_THREAD_BLOCKED) return 0;
    return editek_thread_set_ready(thread);
}

uint32_t scheduler_current_tid(void) {
    return managed_current ? managed_current->tid : 0;
}

editek_process_t *scheduler_current_process(void) {
    return managed_current ? managed_current->owner : 0;
}
editek_process_manager_t *scheduler_process_manager(void) {
    return managed_threads ? managed_threads->processes : 0;
}
int scheduler_exit_current(int32_t code) {
    if(!managed_current || !managed_threads) return 0;
    editek_thread_t *exiting=managed_current;
    editek_process_t *owner=exiting->owner;
    int another_live_thread=0;
    if(owner) {
        for(unsigned i=0;i<EDI_THREAD_MAX;i++) {
            editek_thread_t *candidate=&managed_threads->threads[i];
            if(candidate!=exiting && candidate->owner==owner &&
               candidate->state!=EDI_THREAD_UNUSED &&
               candidate->state!=EDI_THREAD_DEAD) {
                another_live_thread=1;
                break;
            }
        }
    }
    if(!editek_thread_exit(exiting,code)) return 0;
    if(owner && !another_live_thread)
        (void)editek_process_exit(owner,code);
    managed_pending_reap=exiting;
    scheduler_yield_managed();
    for(;;) __asm__ volatile("cli; hlt");
}


static void managed_restore_after_switch_failure(editek_thread_t *previous,
                                                  editek_thread_t *next) {
    if (next && next->state == EDI_THREAD_RUNNING)
        next->state = EDI_THREAD_READY;
    if (next && next->owner && (!previous || next->owner != previous->owner) &&
        next->owner->state == EDI_PROCESS_RUNNING) {
        (void)editek_process_set_blocked(next->owner);
        (void)editek_process_set_ready(next->owner);
    }
    if (previous) {
        if (previous->state == EDI_THREAD_BLOCKED ||
            previous->state == EDI_THREAD_READY)
            previous->state = EDI_THREAD_RUNNING;
        if (previous->owner) {
            if (previous->owner->state == EDI_PROCESS_BLOCKED ||
                previous->owner->state == EDI_PROCESS_CREATED)
                (void)editek_process_set_ready(previous->owner);
            if (previous->owner->state == EDI_PROCESS_READY)
                (void)editek_process_set_running(previous->owner);
            (void)editek_as_activate(&previous->owner->address_space);
        } else {
            (void)editek_as_activate_kernel(managed_threads->processes->address_spaces);
        }
        (void)editek_tss_set_kernel_stack(previous->kernel_stack_top);
        managed_current = previous;
    } else {
        managed_current = 0;
        (void)editek_as_activate_kernel(managed_threads->processes->address_spaces);
    }
    managed_switch_failed = 1;
}

static void scheduler_yield_managed_internal(int reap_dead) {
    if(reap_dead) managed_reap_pending();
    editek_thread_t *previous=managed_current;
    if(previous && previous->state==EDI_THREAD_RUNNING)
        previous->state=EDI_THREAD_READY;

    /* Return to the desktop bootstrap at each timer quantum. The bootstrap
       drives the next runnable thread after processing input and redraws. */
    if (previous && preemptive_active && !reap_dead) {
        if (previous->owner &&
            previous->owner->state == EDI_PROCESS_RUNNING) {
            (void)editek_process_set_blocked(previous->owner);
            (void)editek_process_set_ready(previous->owner);
        }
        if (managed_bootstrap_rsp &&
            editek_as_activate_kernel(managed_threads->processes->address_spaces)) {
            unsigned previous_slot =
                (unsigned)(previous - managed_threads->threads);
            managed_cursor = (previous_slot + 1u) % EDI_THREAD_MAX;
            managed_current = 0;
            scheduler_context_switch((uint64_t **)&previous->saved_rsp,
                                  managed_bootstrap_rsp,
                                  &previous->fpu_state, &bootstrap_fpu_state);
            return;
        }
        previous->state = EDI_THREAD_RUNNING;
        managed_current = previous;
        if (previous->owner) {
            if (previous->owner->state == EDI_PROCESS_READY)
                (void)editek_process_set_running(previous->owner);
            (void)editek_as_activate(&previous->owner->address_space);
        }
        (void)editek_tss_set_kernel_stack(previous->kernel_stack_top);
        return;
    }

    unsigned start=previous ? (unsigned)(previous-managed_threads->threads) :
                    (managed_cursor+EDI_THREAD_MAX-1u)%EDI_THREAD_MAX;
    editek_thread_t *next=0;
    for(unsigned step=1;step<=EDI_THREAD_MAX;step++) {
        unsigned slot=(start+step)%EDI_THREAD_MAX;
        editek_thread_t *candidate=&managed_threads->threads[slot];
        if(candidate->state==EDI_THREAD_READY && candidate->saved_rsp) {
            next=candidate; managed_cursor=slot; break;
        }
    }
    if(previous && previous->owner && previous->owner!=(next?next->owner:0) &&
       previous->owner->state==EDI_PROCESS_RUNNING &&
       !managed_has_running_thread(previous->owner)) {
        (void)editek_process_set_blocked(previous->owner);
        (void)editek_process_set_ready(previous->owner);
    }
    if(!next) {
        managed_current=0;
        (void)editek_as_activate_kernel(managed_threads->processes->address_spaces);
        if(preemptive_active && !managed_has_blocked_thread())
            preemptive_active=0;
        if(previous) {
            scheduler_context_switch((uint64_t **)&previous->saved_rsp,managed_bootstrap_rsp,
                                     &previous->fpu_state, &bootstrap_fpu_state);
            if(reap_dead) managed_reap_pending();
        }
        return;
    }
    if(next->owner->state==EDI_PROCESS_CREATED || next->owner->state==EDI_PROCESS_BLOCKED)
        (void)editek_process_set_ready(next->owner);
    if(next->owner->state==EDI_PROCESS_READY &&
       !editek_process_set_running(next->owner)) {
        managed_restore_after_switch_failure(previous,next);
        return;
    }
    if(!editek_as_activate(&next->owner->address_space)) {
        managed_restore_after_switch_failure(previous,next);
        return;
    }
    if(!editek_tss_set_kernel_stack(next->kernel_stack_top)) {
        managed_restore_after_switch_failure(previous,next);
        return;
    }
    if(next->state!=EDI_THREAD_READY || !editek_thread_set_running(next)) {
        managed_restore_after_switch_failure(previous,next);
        return;
    }
    managed_current=next;
    if(next==previous) return;
    if(previous)
        scheduler_context_switch((uint64_t **)&previous->saved_rsp,
                                  (uint64_t *)(uintptr_t)next->saved_rsp,
                                  &previous->fpu_state, &next->fpu_state);
    else
        scheduler_context_switch(&managed_bootstrap_rsp,
                                  (uint64_t *)(uintptr_t)next->saved_rsp,
                                  &bootstrap_fpu_state, &next->fpu_state);
    if(reap_dead) managed_reap_pending();
}
static void scheduler_yield_managed(void) {
    scheduler_yield_managed_internal(1);
}

static void task_bootstrap(void) {
    if(current_task<0 || current_task>=SCHEDULER_MAX_TASKS)
        for(;;) __asm__ volatile("cli; hlt");
    task_t *task=&tasks[current_task];
    if (preemptive_active) __asm__ volatile("sti" ::: "memory");
    task->entry(task->argument);
    task->state=TASK_DEAD;
    if(preemptive_active) {
        for(;;) __asm__ volatile("sti; hlt");
    }
    scheduler_yield();
    for(;;) __asm__ volatile("cli; hlt");
}

int scheduler_init(void) {
    __asm__ volatile("cli");
    for(unsigned i=0;i<SCHEDULER_MAX_TASKS;++i) {
        if(tasks[i].stack_physical) (void)pmm_free_page(tasks[i].stack_physical);
        tasks[i].stack_pointer=0;
        tasks[i].interrupt_frame=0;
        tasks[i].stack_physical=0;
        tasks[i].entry=0;
        tasks[i].argument=0;
        tasks[i].state=TASK_UNUSED;
    }
    current_task=-1;
    bootstrap_stack_pointer=0;
    created_tasks=0;
    preemptive_active=0;
    managed_threads=0; managed_current=0; managed_pending_reap=0;
    managed_bootstrap_rsp=0; managed_cursor=0; task_cursor=0;
    editek_fpu_state_capture(&bootstrap_fpu_state);
    return 1;
}

int scheduler_create(editek_task_entry_t entry,void *argument) {
    if(!entry || preemptive_active) return 0;
    unsigned slot;
    for(slot=0;slot<SCHEDULER_MAX_TASKS;++slot)
        if(tasks[slot].state==TASK_UNUSED) break;
    if(slot==SCHEDULER_MAX_TASKS) return 0;
    uint64_t physical=pmm_alloc_page();
    if(!physical) return 0;
    uint8_t *stack=(uint8_t *)pmm_phys_to_virt(physical);
    if(!stack) { (void)pmm_free_page(physical); return 0; }
    memset(stack,0,TASK_STACK_SIZE);

    uint64_t *coop_top=(uint64_t *)(void *)(stack+TASK_STACK_SIZE);
    /* Six callee-saved slots plus the bootstrap return address.  Starting
       at top-64 leaves RSP 8-byte aligned after ret, as SysV requires. */
    uint64_t *coop=coop_top-8;
    coop[0]=0; coop[1]=0; coop[2]=0; coop[3]=0; coop[4]=0; coop[5]=0;
    coop[6]=(uint64_t)(uintptr_t)task_bootstrap;

    /* A task begins with a normal cooperative context. Timer IRQs save
       the handler continuation through editek_context_switch, so a task
       can be resumed whether it has started yet or has been preempted. */
    tasks[slot].stack_pointer=coop;
    tasks[slot].interrupt_frame=0;
    tasks[slot].stack_physical=physical;
    tasks[slot].entry=entry;
    tasks[slot].argument=argument;
    editek_fpu_state_init(&tasks[slot].fpu_state);
    tasks[slot].state=TASK_READY;
    ++created_tasks;
    return 1;
}

static void scheduler_reap_dead(void) {
    for(unsigned i=0;i<SCHEDULER_MAX_TASKS;++i) {
        if(tasks[i].state!=TASK_DEAD || (int)i==current_task) continue;
        if(tasks[i].stack_physical) (void)pmm_free_page(tasks[i].stack_physical);
        tasks[i].stack_pointer=0;
        tasks[i].interrupt_frame=0;
        tasks[i].stack_physical=0;
        tasks[i].entry=0;
        tasks[i].argument=0;
        tasks[i].state=TASK_UNUSED;
    }
}

void scheduler_yield(void) {
    if(managed_threads) { scheduler_yield_managed(); return; }
    scheduler_reap_dead();
    int previous=current_task;
    if(previous>=0 && tasks[previous].state==TASK_RUNNING)
        tasks[previous].state=TASK_READY;
    int next=-1;
    for(unsigned step=1;step<=SCHEDULER_MAX_TASKS;++step) {
        unsigned candidate=previous<0 ? step-1 : ((unsigned)previous+step)%SCHEDULER_MAX_TASKS;
        if(tasks[candidate].state==TASK_READY) { next=(int)candidate; break; }
    }
    if(next<0) {
        current_task=-1;
        if(previous>=0) scheduler_context_switch(&tasks[previous].stack_pointer,
            bootstrap_stack_pointer, &tasks[previous].fpu_state,
            &bootstrap_fpu_state);
        return;
    }
    tasks[next].state=TASK_RUNNING;
    current_task=next;
    if(previous<0) scheduler_context_switch(&bootstrap_stack_pointer,
        tasks[next].stack_pointer, &bootstrap_fpu_state,
        &tasks[next].fpu_state);
    else scheduler_context_switch(&tasks[previous].stack_pointer,
        tasks[next].stack_pointer, &tasks[previous].fpu_state,
        &tasks[next].fpu_state);
}

uint64_t *scheduler_on_timer(uint64_t *frame) {
    if (!frame || !preemptive_active) return frame;
    if(managed_threads) {
        if(managed_current)
            managed_current->interrupt_frame=(uint64_t)(uintptr_t)frame;
        scheduler_yield_managed_internal(0);
        return frame;
    }

    int previous=current_task;
    if (previous>=0 && previous<SCHEDULER_MAX_TASKS) {
        tasks[previous].interrupt_frame=frame;
        if (tasks[previous].state==TASK_RUNNING)
            tasks[previous].state=TASK_READY;
    }

    int next=-1;
    unsigned start=previous>=0 ? (unsigned)previous : task_cursor;
    for (unsigned step=1;step<=SCHEDULER_MAX_TASKS;step++) {
        unsigned slot=(start+step)%SCHEDULER_MAX_TASKS;
        if (tasks[slot].state==TASK_READY && tasks[slot].stack_pointer) {
            next=(int)slot;
            break;
        }
    }

    if (next>=0) {
        tasks[next].state=TASK_RUNNING;
        current_task=next;
        task_cursor=(unsigned)next;
        if (next==previous) return frame;
        if (previous>=0)
            scheduler_context_switch(&tasks[previous].stack_pointer,
                                  tasks[next].stack_pointer,
                                  &tasks[previous].fpu_state,
                                  &tasks[next].fpu_state);
        else
            scheduler_context_switch(&bootstrap_stack_pointer,
                                  tasks[next].stack_pointer,
                                  &bootstrap_fpu_state,
                                  &tasks[next].fpu_state);
        /* This continuation runs only when this interrupted context is
           scheduled again; its original hardware frame is still on-stack. */
        return frame;
    }

    if (previous>=0 && bootstrap_stack_pointer) {
        current_task=-1;
        preemptive_active=0;
        scheduler_context_switch(&tasks[previous].stack_pointer,
                              bootstrap_stack_pointer,
                              &tasks[previous].fpu_state,
                              &bootstrap_fpu_state);
        return frame;
    }

    current_task=-1;
    preemptive_active=0;
    return frame;
}

int scheduler_start_preemptive(void) {
    if (preemptive_active || current_task!=-1) return 0;
    if(managed_threads) {
        int managed_found=0;
        for(unsigned i=0;i<EDI_THREAD_MAX;i++)
            if(managed_threads->threads[i].state==EDI_THREAD_READY &&
               managed_threads->threads[i].saved_rsp) managed_found=1;
        if(!managed_found) return 0;
        managed_bootstrap_rsp=0;
        managed_cursor=0;
        preemptive_active=1;
        while(preemptive_active) __asm__ volatile("sti; hlt" ::: "memory");
        managed_reap_pending();
        return 1;
    }
    int found=0;
    for (unsigned i=0;i<SCHEDULER_MAX_TASKS;i++)
        if (tasks[i].state==TASK_READY && tasks[i].stack_pointer) found=1;
    if (!found) return 0;

    bootstrap_stack_pointer=0;
    task_cursor=SCHEDULER_MAX_TASKS-1u;
    preemptive_active=1;
    /* The first PIT IRQ captures the bootstrap continuation. New tasks
       start from cooperative contexts; later IRQs preempt those contexts. */
    while (preemptive_active) __asm__ volatile("sti; hlt" ::: "memory");
    scheduler_reap_dead();
    return 1;
}

int scheduler_all_done(void) {
    if(managed_threads) {
        for(unsigned i=0;i<EDI_THREAD_MAX;i++)
            if(managed_threads->threads[i].state==EDI_THREAD_READY ||
               managed_threads->threads[i].state==EDI_THREAD_RUNNING) return 0;
        return 1;
    }
    for(unsigned i=0;i<SCHEDULER_MAX_TASKS;++i)
        if(tasks[i].state==TASK_READY || tasks[i].state==TASK_RUNNING) return 0;
    return 1;
}
uint32_t scheduler_task_count(void) { return managed_threads ? editek_thread_count(managed_threads) : created_tasks; }
