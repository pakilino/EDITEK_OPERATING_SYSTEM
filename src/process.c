#include "process.h"
#include <stddef.h>
#include <stdint.h>

static void copy_name(char *dst,const char *src) {
    size_t i=0;
    for(;i<EDI_PROCESS_NAME_MAX && src[i];++i) dst[i]=src[i];
    dst[i]=0;
}
static void reset_file_descriptors(editek_process_t *process) {
    for (size_t i = 0; i < EDI_PROCESS_FD_MAX; ++i) {
        process->file_descriptors[i].node = -1;
        process->file_descriptors[i].flags = 0;
        process->file_descriptors[i].offset = 0;
    }
}
static int valid(const editek_process_t *p) {
    return p && p->pid && p->state!=EDI_PROCESS_UNUSED;
}
int editek_process_manager_init(editek_process_manager_t *m,editek_as_manager_t *spaces) {
    if(!m||!spaces||!spaces->kernel.alloc_page||!spaces->kernel.free_page||
       !spaces->kernel.phys_to_virt) return 0;
    for(size_t i=0;i<EDI_PROCESS_MAX;i++) {
        m->processes[i].pid=0; m->processes[i].parent_pid=0;
        m->processes[i].state=EDI_PROCESS_UNUSED; m->processes[i].exit_code=0;
        m->processes[i].termination_requested=0;
        m->processes[i].kernel_stack_physical=0;
        m->processes[i].kernel_stack_virtual=0;
        m->processes[i].capabilities=0;
        m->processes[i].user_heap_base=0;
        m->processes[i].user_heap_break=0;
        m->processes[i].user_heap_limit=0;
        m->processes[i].app_data_root[0]=0;
        m->processes[i].address_space.initialized=0;
        m->processes[i].address_space.manager=0;
        m->processes[i].name[0]=0;
        reset_file_descriptors(&m->processes[i]);
    }
    m->address_spaces=spaces; m->next_pid=1; m->live_count=0; m->initialized=1;
    return 1;
}
editek_process_t *editek_process_create(editek_process_manager_t *m,uint32_t parent,const char *name) {
    if(!m||!m->initialized||!name||!name[0]||m->next_pid==0) return 0;
    if(parent && !editek_process_find(m,parent)) return 0;
    size_t slot;
    for(slot=0;slot<EDI_PROCESS_MAX;slot++)
        if(m->processes[slot].state==EDI_PROCESS_UNUSED) break;
    if(slot==EDI_PROCESS_MAX) return 0;
    editek_process_t *p=&m->processes[slot];
    if(!editek_as_create(m->address_spaces,&p->address_space)) return 0;
    uint64_t stack=m->address_spaces->kernel.alloc_page(m->address_spaces->kernel.context);
    if(!stack||(stack&4095u)) {
        if(stack) m->address_spaces->kernel.free_page(m->address_spaces->kernel.context,stack);
        (void)editek_as_destroy(&p->address_space); return 0;
    }
    uint8_t *bytes=(uint8_t *)m->address_spaces->kernel.phys_to_virt(
        m->address_spaces->kernel.context,stack);
    if(!bytes) {
        m->address_spaces->kernel.free_page(m->address_spaces->kernel.context,stack);
        (void)editek_as_destroy(&p->address_space); return 0;
    }
    for(size_t i=0;i<EDI_PROCESS_KERNEL_STACK_SIZE;i++) bytes[i]=0;
    p->pid=m->next_pid++; p->parent_pid=parent; p->state=EDI_PROCESS_CREATED;
    p->exit_code=0; p->termination_requested=0;
    p->kernel_stack_physical=stack;
    p->capabilities=0;
    p->user_heap_base=0; p->user_heap_break=0; p->user_heap_limit=0;
    p->app_data_root[0]=0;
    p->kernel_stack_virtual=(void *)(bytes+EDI_PROCESS_KERNEL_STACK_SIZE);
    copy_name(p->name,name);
    reset_file_descriptors(p);
    ++m->live_count;
    return p;
}
editek_process_t *editek_process_find(editek_process_manager_t *m,uint32_t pid) {
    if(!m||!m->initialized||!pid) return 0;
    for(size_t i=0;i<EDI_PROCESS_MAX;i++)
        if(m->processes[i].pid==pid&&valid(&m->processes[i])) return &m->processes[i];
    return 0;
}
int editek_process_set_ready(editek_process_t *p) {
    if(!valid(p)||(p->state!=EDI_PROCESS_CREATED&&p->state!=EDI_PROCESS_BLOCKED)) return 0;
    p->state=EDI_PROCESS_READY; return 1;
}
int editek_process_set_running(editek_process_t *p) {
    if(!valid(p)||p->state!=EDI_PROCESS_READY) return 0;
    p->state=EDI_PROCESS_RUNNING; return 1;
}
int editek_process_set_blocked(editek_process_t *p) {
    if(!valid(p)||p->state!=EDI_PROCESS_RUNNING) return 0;
    p->state=EDI_PROCESS_BLOCKED; return 1;
}
int editek_process_exit(editek_process_t *p,int32_t code) {
    if(!valid(p)||p->state==EDI_PROCESS_EXITED) return 0;
    p->exit_code=code; p->state=EDI_PROCESS_EXITED; return 1;
}
int editek_process_request_exit(editek_process_t *p, int32_t code) {
    if (!valid(p) || p->state == EDI_PROCESS_EXITED) return 0;
    p->termination_requested = 1;
    p->exit_code = code;
    return 1;
}
int editek_process_reap(editek_process_manager_t *m,uint32_t pid) {
    editek_process_t *p=editek_process_find(m,pid);
    if(!p||p->state!=EDI_PROCESS_EXITED) return 0;
    if(p->address_space.initialized&&!editek_as_destroy(&p->address_space)) return 0;
    if(p->kernel_stack_physical)
        m->address_spaces->kernel.free_page(m->address_spaces->kernel.context,p->kernel_stack_physical);
    p->kernel_stack_physical=0; p->kernel_stack_virtual=0; p->pid=0; p->parent_pid=0;
    p->exit_code=0; p->termination_requested=0;
    p->name[0]=0; p->state=EDI_PROCESS_UNUSED;
    p->capabilities=0;
    p->user_heap_base=0; p->user_heap_break=0; p->user_heap_limit=0;
    p->app_data_root[0]=0;
    reset_file_descriptors(p);
    if(m->live_count) --m->live_count;
    return 1;
}
uint32_t editek_process_count(const editek_process_manager_t *m) {
    return m&&m->initialized?m->live_count:0;
}

int editek_process_path_allowed(const editek_process_t *process,
                                const char *path) {
    if (!process || !path || !path[0]) return 0;
    if (!process->app_data_root[0]) return 1;
    size_t length = 0;
    while (process->app_data_root[length]) ++length;
    for (size_t i = 0; i < length; ++i)
        if (!path[i] || path[i] != process->app_data_root[i]) return 0;
    return path[length] == 0 || path[length] == '/';
}

int editek_process_has_capability(const editek_process_t *process,
                                  uint32_t capability) {
    return process && capability &&
           (process->capabilities & capability) == capability;
}
