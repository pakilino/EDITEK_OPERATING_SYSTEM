#ifndef EDITEK_SCHEDULER_H
#define EDITEK_SCHEDULER_H
#include <stdint.h>
#include "thread.h"
typedef void (*editek_task_entry_t)(void *argument);
int scheduler_init(void);
int scheduler_create(editek_task_entry_t entry,void *argument);
int scheduler_bind_thread_manager(editek_thread_manager_t *manager);
int scheduler_enable_preemption(void);
uint32_t scheduler_reap_exited_processes(void);
editek_thread_t *scheduler_create_thread(uint32_t pid,const char *name,editek_task_entry_t entry,void *argument);
void scheduler_yield(void);
int scheduler_block_current(void);
struct editek_spinlock;
int scheduler_block_current_unlock(struct editek_spinlock *lock);
int scheduler_wake_thread(uint32_t tid);
uint32_t scheduler_current_tid(void);
editek_process_t *scheduler_current_process(void);
editek_process_manager_t *scheduler_process_manager(void);
int scheduler_exit_current(int32_t code);
uint64_t *scheduler_on_timer(uint64_t *interrupt_frame);
/* Requires the PIT/IRQ0 timer to be initialized. Enables UP preemption for
 * either kernel tasks or scheduler-managed process threads. */
int scheduler_start_preemptive(void);
int scheduler_all_done(void);
uint32_t scheduler_task_count(void);
#endif
