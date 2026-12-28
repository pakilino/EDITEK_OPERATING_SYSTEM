#ifndef EDITEK_THREAD_H
#define EDITEK_THREAD_H
#include <stdint.h>
#include "process.h"
#include "fpu.h"

#define EDI_THREAD_MAX 128u
#define EDI_THREAD_STACK_SIZE 4096u
#define EDI_THREAD_NAME_MAX 31u

typedef enum {
    EDI_THREAD_UNUSED=0, EDI_THREAD_READY, EDI_THREAD_RUNNING,
    EDI_THREAD_BLOCKED, EDI_THREAD_DEAD
} editek_thread_state_t;

typedef struct {
    uint32_t tid;
    uint32_t owner_pid;
    editek_process_t *owner;
    editek_thread_state_t state;
    int32_t exit_code;
    uint64_t kernel_stack_physical;
    uintptr_t kernel_stack_base;
    uintptr_t kernel_stack_top;
    uint64_t address_space_root;
    uint64_t saved_rsp;
    uint64_t interrupt_frame;
    editek_fpu_state_t fpu_state;
    void (*entry)(void *);
    void *argument;
    char name[EDI_THREAD_NAME_MAX + 1u];
} editek_thread_t;

typedef struct {
    editek_process_manager_t *processes;
    editek_thread_t threads[EDI_THREAD_MAX];
    uint32_t next_tid;
    uint32_t live_count;
    int initialized;
} editek_thread_manager_t;

int editek_thread_manager_init(editek_thread_manager_t *, editek_process_manager_t *);
editek_thread_t *editek_thread_create(editek_thread_manager_t *, uint32_t, const char *, void (*)(void *), void *);
editek_thread_t *editek_thread_find(editek_thread_manager_t *, uint32_t);
int editek_thread_prepare_context(editek_thread_t *, uintptr_t bootstrap);
int editek_thread_set_running(editek_thread_t *);
int editek_thread_set_blocked(editek_thread_t *);
int editek_thread_set_ready(editek_thread_t *);
int editek_thread_exit(editek_thread_t *, int32_t);
int editek_thread_reap(editek_thread_manager_t *, uint32_t);
uint32_t editek_thread_count(const editek_thread_manager_t *);
#endif
