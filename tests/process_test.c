#include "process.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define PAGE_COUNT 256
static uint8_t pages[PAGE_COUNT][4096];
static int used[PAGE_COUNT];
static uint64_t alloc_page(void *ctx) {
    (void)ctx;
    for(unsigned i=1;i<PAGE_COUNT;i++) if(!used[i]) { used[i]=1; memset(pages[i],0,4096); return (uint64_t)i*4096; }
    return 0;
}
static void free_page(void *ctx,uint64_t p) {
    (void)ctx; unsigned i=(unsigned)(p/4096); assert(i<PAGE_COUNT&&used[i]); used[i]=0;
}
static void *phys_to_virt(void *ctx,uint64_t p) {
    (void)ctx; unsigned i=(unsigned)(p/4096); return i<PAGE_COUNT&&used[i]?pages[i]:0;
}
static void invalidate(void *ctx,uint64_t va) {(void)ctx;(void)va;}
static int activate(void *ctx,uint64_t root) {(void)ctx;return root!=0;}
int main(void) {
    vmm_space_t kernel;
    assert(vmm_space_init(&kernel,alloc_page(0),0,alloc_page,free_page,phys_to_virt,invalidate));
    editek_as_manager_t spaces;
    assert(editek_as_manager_init(&spaces,&kernel,activate,0));
    editek_process_manager_t manager;
    assert(editek_process_manager_init(&manager,&spaces));
    editek_process_t *p=editek_process_create(&manager,0,"init");
    assert(p&&p->pid==1&&p->state==EDI_PROCESS_CREATED);
    assert(p->kernel_stack_virtual&&p->kernel_stack_physical);
    assert(p->capabilities == 0 && p->app_data_root[0] == 0 &&
           p->termination_requested == 0);
    assert(!editek_process_has_capability(p, EDI_PROCESS_CAP_WINDOW));
    p->capabilities = EDI_PROCESS_CAP_WINDOW | EDI_PROCESS_CAP_FILE_READ;
    assert(editek_process_has_capability(p, EDI_PROCESS_CAP_WINDOW));
    assert(editek_process_has_capability(p, EDI_PROCESS_CAP_FILE_READ));
    assert(!editek_process_has_capability(p, EDI_PROCESS_CAP_FILE_WRITE));
    assert(!editek_process_has_capability(p,
        EDI_PROCESS_CAP_FILE_READ | EDI_PROCESS_CAP_FILE_WRITE));
    strcpy(p->app_data_root, "/USER/APPDATA/notepad");
    assert(editek_process_path_allowed(p, "/USER/APPDATA/notepad"));
    assert(editek_process_path_allowed(p,
        "/USER/APPDATA/notepad/NOTES.TXT"));
    assert(!editek_process_path_allowed(p,
        "/USER/APPDATA/notepad-other/NOTES.TXT"));
    assert(!editek_process_path_allowed(p, "/SYSTEM/CONFIG.TXT"));
    for (size_t i = 0; i < EDI_PROCESS_FD_MAX; ++i)
        assert(p->file_descriptors[i].node == -1);
    assert(editek_process_count(&manager)==1);
    assert(editek_process_find(&manager,p->pid)==p);
    assert(!editek_process_create(&manager,999,"orphan"));
    assert(editek_process_set_ready(p)); assert(editek_process_set_running(p));
    assert(!editek_process_set_ready(p)); assert(editek_process_set_blocked(p));
    assert(editek_process_set_ready(p)); assert(editek_process_set_running(p));
    p->file_descriptors[0].node = 2;
    p->file_descriptors[0].flags = EDI_FD_READ;
    p->file_descriptors[0].offset = 128u;
    assert(editek_process_request_exit(p, -9));
    assert(p->termination_requested && p->exit_code == -9);
    assert(editek_process_exit(p,23)); assert(p->exit_code==23);
    assert(!editek_process_request_exit(p, 0));
    assert(!editek_process_set_running(p));
    uint32_t pid=p->pid;
    assert(editek_process_reap(&manager,pid));
    assert(!editek_process_find(&manager,pid));
    assert(p->capabilities == 0 && p->app_data_root[0] == 0 &&
           p->termination_requested == 0);
    assert(editek_process_count(&manager)==0);
    p = editek_process_create(&manager, 0, "next");
    assert(p && p->capabilities == 0 && p->termination_requested == 0 &&
           p->file_descriptors[0].node == -1 &&
           p->file_descriptors[0].flags == 0 &&
           p->file_descriptors[0].offset == 0);
    assert(editek_process_exit(p, 0));
    assert(editek_process_reap(&manager, p->pid));
    puts("process manager tests passed");
    return 0;
}
