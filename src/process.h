#ifndef EDITEK_PROCESS_H
#define EDITEK_PROCESS_H
#include <stdint.h>
#include "address_space.h"

#define EDI_PROCESS_MAX 32u
#define EDI_PROCESS_NAME_MAX 31u
#define EDI_PROCESS_KERNEL_STACK_SIZE 4096u
#define EDI_PROCESS_FD_MAX 16u
#define EDI_PROCESS_FD_BASE 3u
#define EDI_PROCESS_DATA_ROOT_MAX 47u
#define EDI_FD_READ 0x01u
#define EDI_FD_WRITE 0x02u
#define EDI_FD_DIRECTORY 0x04u

#define EDI_PROCESS_CAP_WINDOW          0x0001u
#define EDI_PROCESS_CAP_FILE_READ       0x0002u
#define EDI_PROCESS_CAP_FILE_WRITE      0x0004u
#define EDI_PROCESS_CAP_CLIPBOARD_READ  0x0008u
#define EDI_PROCESS_CAP_CLIPBOARD_WRITE 0x0010u
#define EDI_PROCESS_CAP_ALL (EDI_PROCESS_CAP_WINDOW | \
    EDI_PROCESS_CAP_FILE_READ | EDI_PROCESS_CAP_FILE_WRITE | \
    EDI_PROCESS_CAP_CLIPBOARD_READ | EDI_PROCESS_CAP_CLIPBOARD_WRITE)

typedef enum {
    EDI_PROCESS_UNUSED=0, EDI_PROCESS_CREATED, EDI_PROCESS_READY,
    EDI_PROCESS_RUNNING, EDI_PROCESS_BLOCKED, EDI_PROCESS_EXITED
} editek_process_state_t;

typedef struct {
    int32_t node;
    uint32_t flags;
    uint64_t offset;
} editek_file_descriptor_t;

typedef struct {
    uint32_t pid, parent_pid;
    editek_process_state_t state;
    uint32_t capabilities;
    int32_t exit_code;
    uint32_t termination_requested;
    uint64_t kernel_stack_physical;
    void *kernel_stack_virtual;
    editek_address_space_t address_space;
    uint64_t user_heap_base;
    uint64_t user_heap_break;
    uint64_t user_heap_limit;
    char app_data_root[EDI_PROCESS_DATA_ROOT_MAX + 1u];
    char name[EDI_PROCESS_NAME_MAX+1u];
    editek_file_descriptor_t file_descriptors[EDI_PROCESS_FD_MAX];
} editek_process_t;

typedef struct {
    editek_as_manager_t *address_spaces;
    editek_process_t processes[EDI_PROCESS_MAX];
    uint32_t next_pid, live_count;
    int initialized;
} editek_process_manager_t;

int editek_process_manager_init(editek_process_manager_t *, editek_as_manager_t *);
editek_process_t *editek_process_create(editek_process_manager_t *, uint32_t, const char *);
editek_process_t *editek_process_find(editek_process_manager_t *, uint32_t);
int editek_process_set_ready(editek_process_t *);
int editek_process_set_running(editek_process_t *);
int editek_process_set_blocked(editek_process_t *);
int editek_process_exit(editek_process_t *, int32_t);
int editek_process_request_exit(editek_process_t *, int32_t);
int editek_process_reap(editek_process_manager_t *, uint32_t);
uint32_t editek_process_count(const editek_process_manager_t *);
int editek_process_has_capability(const editek_process_t *, uint32_t);
int editek_process_path_allowed(const editek_process_t *, const char *);
#endif
