#ifndef EDITEK_SCHEDULER_H
#define EDITEK_SCHEDULER_H

#include <stdint.h>

typedef void (*editek_task_entry_t)(void *argument);

/* Cooperative kernel tasks; each task owns one physical 4 KiB stack page. */
int scheduler_init(void);
int scheduler_create(editek_task_entry_t entry, void *argument);
void scheduler_yield(void);
int scheduler_all_done(void);
uint32_t scheduler_task_count(void);

#endif
