#ifndef EDITEK_SCHEDULER_H
#define EDITEK_SCHEDULER_H
#include <stdint.h>
typedef void (*editek_task_entry_t)(void *argument);
int scheduler_init(void);
int scheduler_create(editek_task_entry_t entry,void *argument);
void scheduler_yield(void);
uint64_t *scheduler_on_timer(uint64_t *interrupt_frame);
int scheduler_start_preemptive(void);
int scheduler_all_done(void);
uint32_t scheduler_task_count(void);
#endif
