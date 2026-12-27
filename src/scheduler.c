#include "scheduler.h"
#include "memory.h"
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
    task_state_t state;
} task_t;

static task_t tasks[SCHEDULER_MAX_TASKS];
static int current_task=-1;
static uint64_t *bootstrap_stack_pointer;
static uint64_t *bootstrap_interrupt_frame;
static uint32_t created_tasks;
static volatile int preemptive_active;

extern void editek_context_switch(uint64_t **old_stack, uint64_t *new_stack);
extern void editek_preemptive_task_entry(void);
extern void *memset(void *destination,int value,size_t count);
extern void boot_diag(const char *message);

static uint16_t kernel_cs(void) {
    uint16_t value;
    __asm__ volatile("mov %%cs,%0":"=r"(value));
    return value;
}

void task_bootstrap(void) {
    boot_diag("EDITEK PREEMPT: TASK ENTRY\r\n");
    if(current_task<0 || current_task>=SCHEDULER_MAX_TASKS)
        for(;;) __asm__ volatile("cli; hlt");
    task_t *task=&tasks[current_task];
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
    bootstrap_interrupt_frame=0;
    created_tasks=0;
    preemptive_active=0;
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

    /* The cooperative frame is replaced with an IRQ frame only when
       preemptive mode starts; the two frame formats must never overlap live. */
    tasks[slot].stack_pointer=coop;
    tasks[slot].interrupt_frame=0;
    tasks[slot].stack_physical=physical;
    tasks[slot].entry=entry;
    tasks[slot].argument=argument;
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
        if(previous>=0) editek_context_switch(&tasks[previous].stack_pointer,bootstrap_stack_pointer);
        return;
    }
    tasks[next].state=TASK_RUNNING;
    current_task=next;
    if(previous<0) editek_context_switch(&bootstrap_stack_pointer,tasks[next].stack_pointer);
    else editek_context_switch(&tasks[previous].stack_pointer,tasks[next].stack_pointer);
}

uint64_t *scheduler_on_timer(uint64_t *frame) {
    if (!preemptive_active || !frame) return frame;
    if (current_task < 0) {
        if (!bootstrap_interrupt_frame) {
            bootstrap_interrupt_frame=frame;
            boot_diag("EDITEK PREEMPT: BOOTSTRAP FRAME CAPTURED\r\n");
        }
    } else {
        tasks[current_task].interrupt_frame=frame;
        if (tasks[current_task].state==TASK_RUNNING)
            tasks[current_task].state=TASK_READY;
    }
    scheduler_reap_dead();
    int next=-1;
    for (unsigned step=1;step<=SCHEDULER_MAX_TASKS;++step) {
        unsigned candidate=current_task<0 ? step-1 :
            ((unsigned)current_task+step)%SCHEDULER_MAX_TASKS;
        if (tasks[candidate].state==TASK_READY && tasks[candidate].interrupt_frame) {
            next=(int)candidate;
            break;
        }
    }
    if (next<0) {
        preemptive_active=0;
        current_task=-1;
        return bootstrap_interrupt_frame ? bootstrap_interrupt_frame : frame;
    }
    current_task=next;
    tasks[next].state=TASK_RUNNING;
    boot_diag("EDITEK PREEMPT: SWITCHING TASK\r\n");
    return tasks[next].interrupt_frame;
}

int scheduler_start_preemptive(void) {
    if (preemptive_active || current_task!=-1 || !created_tasks) return 0;
    int ready=0;
    for (unsigned i=0;i<SCHEDULER_MAX_TASKS;++i) {
        if (tasks[i].state!=TASK_READY) continue;
        uint8_t *stack=(uint8_t *)pmm_phys_to_virt(tasks[i].stack_physical);
        if (!stack) return 0;
        uint64_t *top=(uint64_t *)(void *)(stack+TASK_STACK_SIZE);
        uint64_t *irq=top-18;
        for (unsigned j=0;j<15;++j) irq[j]=0;
        irq[15]=(uint64_t)(uintptr_t)editek_preemptive_task_entry;
        irq[16]=kernel_cs();
        irq[17]=0x202u;
        tasks[i].interrupt_frame=irq;
        ++ready;
    }
    if (!ready) return 0;
    bootstrap_interrupt_frame=0;
    boot_diag("EDITEK PREEMPT: STARTING IRQ SCHEDULER\r\n");
    preemptive_active=1;
    while (preemptive_active)
        __asm__ volatile("sti; hlt" ::: "memory");
    scheduler_reap_dead();
    return scheduler_all_done();
}

int scheduler_all_done(void) {
    for(unsigned i=0;i<SCHEDULER_MAX_TASKS;++i)
        if(tasks[i].state==TASK_READY || tasks[i].state==TASK_RUNNING) return 0;
    return 1;
}
uint32_t scheduler_task_count(void) { return created_tasks; }
