#include "scheduler.h"
#include "memory.h"
#include <stddef.h>
#include <stdint.h>

#define SCHEDULER_MAX_TASKS 8
#define TASK_STACK_SIZE 4096u

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_DEAD
} task_state_t;

typedef struct {
    uint64_t *stack_pointer;
    uint64_t stack_physical;
    editek_task_entry_t entry;
    void *argument;
    task_state_t state;
} task_t;

static task_t tasks[SCHEDULER_MAX_TASKS];
static int current_task = -1;
static uint64_t *bootstrap_stack_pointer;
static uint32_t created_tasks;

extern void editek_context_switch(uint64_t **old_stack, uint64_t *new_stack);
extern void *memset(void *destination, int value, size_t count);

static void task_bootstrap(void) {
    if (current_task < 0 || current_task >= SCHEDULER_MAX_TASKS) {
        for (;;) __asm__ volatile ("cli; hlt");
    }
    task_t *task = &tasks[current_task];
    task->entry(task->argument);
    task->state = TASK_DEAD;
    scheduler_yield();
    for (;;) __asm__ volatile ("cli; hlt");
}

int scheduler_init(void) {
    for (unsigned i = 0; i < SCHEDULER_MAX_TASKS; ++i) {
        /* Reinitialization must release any stack pages from an earlier run. */
        if (tasks[i].stack_physical)
            (void)pmm_free_page(tasks[i].stack_physical);
        tasks[i].stack_pointer = 0;
        tasks[i].stack_physical = 0;
        tasks[i].entry = 0;
        tasks[i].argument = 0;
        tasks[i].state = TASK_UNUSED;
    }
    current_task = -1;
    bootstrap_stack_pointer = 0;
    created_tasks = 0;
    return 1;
}

int scheduler_create(editek_task_entry_t entry, void *argument) {
    if (!entry) return 0;
    unsigned slot;
    for (slot = 0; slot < SCHEDULER_MAX_TASKS; ++slot)
        if (tasks[slot].state == TASK_UNUSED) break;
    if (slot == SCHEDULER_MAX_TASKS) return 0;

    uint64_t physical = pmm_alloc_page();
    if (!physical) return 0;
    uint8_t *stack = (uint8_t *)pmm_phys_to_virt(physical);
    if (!stack) {
        (void)pmm_free_page(physical);
        return 0;
    }
    memset(stack, 0, TASK_STACK_SIZE);

    /* Match the six callee-saved pushes performed by editek_context_switch. */
    uint64_t *top = (uint64_t *)(void *)(stack + TASK_STACK_SIZE - sizeof(uint64_t));
    uint64_t *frame = top - 7;
    frame[0] = 0; /* r15 */
    frame[1] = 0; /* r14 */
    frame[2] = 0; /* r13 */
    frame[3] = 0; /* r12 */
    frame[4] = 0; /* rbx */
    frame[5] = 0; /* rbp */
    frame[6] = (uint64_t)(uintptr_t)task_bootstrap;

    tasks[slot].stack_pointer = frame;
    tasks[slot].stack_physical = physical;
    tasks[slot].entry = entry;
    tasks[slot].argument = argument;
    tasks[slot].state = TASK_READY;
    ++created_tasks;
    return 1;
}

static void scheduler_reap_dead(void) {
    for (unsigned i = 0; i < SCHEDULER_MAX_TASKS; ++i) {
        if (tasks[i].state != TASK_DEAD || (int)i == current_task) continue;
        if (tasks[i].stack_physical) (void)pmm_free_page(tasks[i].stack_physical);
        tasks[i].stack_pointer = 0;
        tasks[i].stack_physical = 0;
        tasks[i].entry = 0;
        tasks[i].argument = 0;
        tasks[i].state = TASK_UNUSED;
    }
}

void scheduler_yield(void) {
    scheduler_reap_dead();

    int previous = current_task;
    if (previous >= 0 && tasks[previous].state == TASK_RUNNING)
        tasks[previous].state = TASK_READY;

    int next = -1;
    for (unsigned step = 1; step <= SCHEDULER_MAX_TASKS; ++step) {
        unsigned candidate = previous < 0
            ? step - 1
            : ((unsigned)previous + step) % SCHEDULER_MAX_TASKS;
        if (tasks[candidate].state == TASK_READY) {
            next = (int)candidate;
            break;
        }
    }

    if (next < 0) {
        current_task = -1;
        if (previous >= 0)
            editek_context_switch(&tasks[previous].stack_pointer, bootstrap_stack_pointer);
        return;
    }

    tasks[next].state = TASK_RUNNING;
    current_task = next;
    if (previous < 0)
        editek_context_switch(&bootstrap_stack_pointer, tasks[next].stack_pointer);
    else
        editek_context_switch(&tasks[previous].stack_pointer, tasks[next].stack_pointer);
}

int scheduler_all_done(void) {
    for (unsigned i = 0; i < SCHEDULER_MAX_TASKS; ++i)
        if (tasks[i].state == TASK_READY || tasks[i].state == TASK_RUNNING)
            return 0;
    return 1;
}

uint32_t scheduler_task_count(void) {
    return created_tasks;
}
