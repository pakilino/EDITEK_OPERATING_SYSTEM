#include "syscall.h"
#include "address_space.h"
#include "paging.h"
#include "scheduler.h"
#include "app_data.h"
#include "vfs.h"
#include <stddef.h>
#include <stdint.h>

#define EDITEK_USER_TOP 0x0000800000000000ULL
#define EDITEK_USER_CODE_SIZE 4096u
#define EDITEK_USER_WRITE_MAX 128u
#define EDITEK_PAGE_MASK 0x000ffffffffff000ULL

extern void boot_diag(const char *message);
extern const uint8_t editek_user_test_start[];
extern const uint8_t editek_user_test_end[];
extern int scheduler_exit_current(int32_t code);

static volatile uint32_t test_pid_seen;
static volatile uint32_t test_write_seen;
static volatile uint32_t test_exit_seen;
static volatile uint32_t test_yield_seen;

static int user_range_readable(editek_process_t *process,uint64_t address,
                               uint64_t length) {
    if(!process || !process->address_space.initialized || !length ||
       address>=EDITEK_USER_TOP || length>EDITEK_USER_TOP-address) return 0;
    uint64_t end=address+length;
    for(uint64_t cursor=address;cursor<end;) {
        uint64_t physical=0,flags=0;
        if(!editek_as_translate(&process->address_space,cursor,&physical,&flags) ||
           !(flags&VMM_PAGE_USER)) return 0;
        uint64_t next=(cursor&~(VMM_PAGE_SIZE-1u))+VMM_PAGE_SIZE;
        cursor=next<end?next:end;
    }
    return 1;
}

static int copy_user_bytes(editek_process_t *process,uint8_t *destination,
                           uint64_t source,size_t length) {
    if(!destination || !user_range_readable(process,source,length)) return 0;
    for(size_t i=0;i<length;i++) {
        uint64_t physical=0,flags=0;
        if(!editek_as_translate(&process->address_space,source+i,&physical,&flags) ||
           !(flags&VMM_PAGE_USER)) return 0;
        void *mapped=process->address_space.vmm.phys_to_virt(
            process->address_space.vmm.context,physical&EDITEK_PAGE_MASK);
        if(!mapped) return 0;
        destination[i]=((const uint8_t *)mapped)[physical& (VMM_PAGE_SIZE-1u)];
    }
    return 1;
}

static int valid_user_context(editek_process_t *process,
                               const editek_syscall_frame_t *frame) {
    uint64_t physical=0,flags=0;
    if(!process || !frame || frame->rip>=EDITEK_USER_TOP ||
       frame->rsp==0 || frame->rsp>=EDITEK_USER_TOP) return 0;
    if(!editek_as_translate(&process->address_space,frame->rip,&physical,&flags) ||
       !(flags&VMM_PAGE_USER) || (flags&VMM_PAGE_NO_EXEC)) return 0;
    if(!editek_as_translate(&process->address_space,frame->rsp-1u,&physical,&flags) ||
       !(flags&VMM_PAGE_USER) || !(flags&VMM_PAGE_WRITABLE)) return 0;
    return 1;
}


static int copy_to_user_bytes(editek_process_t *process, uint64_t destination,
                              const uint8_t *source, size_t length) {
    if (!source || !length ||
        destination >= EDITEK_USER_TOP ||
        length > EDITEK_USER_TOP - destination)
        return 0;
    for (size_t i = 0; i < length; ++i) {
        uint64_t physical = 0, flags = 0;
        if (!editek_as_translate(&process->address_space, destination + i,
                                 &physical, &flags) ||
            !(flags & VMM_PAGE_USER) || !(flags & VMM_PAGE_WRITABLE))
            return 0;
        void *mapped = process->address_space.vmm.phys_to_virt(
            process->address_space.vmm.context, physical & EDITEK_PAGE_MASK);
        if (!mapped) return 0;
        ((uint8_t *)mapped)[physical & (VMM_PAGE_SIZE - 1u)] = source[i];
    }
    return 1;
}

static int copy_user_string(editek_process_t *process, uint64_t address,
                            char *destination, size_t capacity) {
    if (!destination || capacity < 2u) return 0;
    for (size_t i = 0; i < capacity; ++i) {
        uint8_t value = 0;
        if (!copy_user_bytes(process, &value, address + i, 1u)) return 0;
        destination[i] = (char)value;
        if (!value) return 1;
    }
    destination[capacity - 1u] = 0;
    return 0;
}

void editek_syscall_dispatch(editek_syscall_frame_t *frame) {
    if(!frame) return;
    extern editek_process_t *scheduler_current_process(void);
    editek_process_t *process=scheduler_current_process();
    if((frame->cs&3u)!=3u || (frame->ss&3u)!=3u ||
       !valid_user_context(process,frame)) {
        frame->rax=(uint64_t)(int64_t)-1;
        return;
    }
    uint64_t number=frame->rax;
    if(number==EDITEK_SYS_GETPID) {
        test_pid_seen=1;
        frame->rax=process->pid;
        return;
    }
    if(number==EDITEK_SYS_WRITE) {
        uint64_t address=frame->rdi,length=frame->rsi;
        uint8_t buffer[EDITEK_USER_WRITE_MAX+1u];
        if(!process || !length || length>EDITEK_USER_WRITE_MAX ||
           !copy_user_bytes(process,buffer,address,(size_t)length)) {
            frame->rax=(uint64_t)(int64_t)-1;
            return;
        }
        buffer[length]=0;
        boot_diag((const char *)buffer);
        test_write_seen=1;
        frame->rax=length;
        return;
    }
    if(number==EDITEK_SYS_YIELD) {
        frame->rax=0;
        scheduler_yield();
        test_yield_seen=1;
        return;
    }
    if (number == EDITEK_SYS_FILE_READ) {
        char name[VFS_NAME_MAX + 1u];
        uint8_t buffer[EDITEK_SYS_FILE_IO_MAX];
        uint64_t capacity = frame->rdx;
        size_t bytes_read = 0;
        if (!process || !capacity || capacity > EDITEK_SYS_FILE_IO_MAX ||
            !copy_user_string(process, frame->rdi, name, sizeof(name)) ||
            !editek_app_file_read(process->name, name, buffer,
                                  (size_t)capacity, &bytes_read) ||
            (bytes_read && !copy_to_user_bytes(process, frame->rsi,
                                               buffer, bytes_read))) {
            frame->rax = (uint64_t)(int64_t)-1;
            return;
        }
        frame->rax = bytes_read;
        return;
    }
    if (number == EDITEK_SYS_FILE_WRITE) {
        char name[VFS_NAME_MAX + 1u];
        uint8_t buffer[EDITEK_SYS_FILE_IO_MAX];
        uint64_t length = frame->rdx;
        if (!process || !length || length > EDITEK_SYS_FILE_IO_MAX ||
            !copy_user_string(process, frame->rdi, name, sizeof(name)) ||
            !copy_user_bytes(process, buffer, frame->rsi, (size_t)length) ||
            !editek_app_file_write(process->name, name, buffer,
                                   (size_t)length)) {
            frame->rax = (uint64_t)(int64_t)-1;
            return;
        }
        frame->rax = length;
        return;
    }
    if (number == EDITEK_SYS_FILE_DELETE) {
        char name[VFS_NAME_MAX + 1u];
        if (!process ||
            !copy_user_string(process, frame->rdi, name, sizeof(name)) ||
            !editek_app_file_delete(process->name, name)) {
            frame->rax = (uint64_t)(int64_t)-1;
            return;
        }
        frame->rax = 0;
        return;
    }
    if(number==EDITEK_SYS_EXIT) {
        if(process && frame->rdi==0 && test_pid_seen && test_write_seen &&
           test_yield_seen)
            test_exit_seen=1;
        (void)scheduler_exit_current((int32_t)frame->rdi);
        for(;;) __asm__ volatile("cli; hlt");
    }
    frame->rax=(uint64_t)(int64_t)-38; /* ENOSYS */
}

int editek_syscall_prepare_test_image(editek_process_t *process,
                                      uint64_t code_address,
                                      uint64_t stack_top) {
    if(!process || !process->address_space.initialized ||
       (code_address&(VMM_PAGE_SIZE-1u)) ||
       (stack_top&(VMM_PAGE_SIZE-1u)) || stack_top<VMM_PAGE_SIZE ||
       code_address>=EDITEK_USER_TOP || stack_top>=EDITEK_USER_TOP)
        return 0;
    size_t code_size=(size_t)(editek_user_test_end-editek_user_test_start);
    if(!code_size || code_size>EDITEK_USER_CODE_SIZE ||
       !editek_as_map_owned(&process->address_space,code_address,VMM_PAGE_USER) ||
       !editek_as_map_owned(&process->address_space,stack_top-VMM_PAGE_SIZE,
                            VMM_PAGE_USER|VMM_PAGE_WRITABLE))
        return 0;
    uint64_t physical=0,flags=0;
    if(!editek_as_translate(&process->address_space,code_address,&physical,&flags) ||
       !(flags&VMM_PAGE_USER)) return 0;
    void *destination=process->address_space.vmm.phys_to_virt(
        process->address_space.vmm.context,physical&EDITEK_PAGE_MASK);
    if(!destination) return 0;
    const uint8_t *source=editek_user_test_start;
    for(size_t i=0;i<code_size;i++) ((uint8_t *)destination)[i]=source[i];
    return 1;
}

void editek_syscall_test_reset(void) {
    test_pid_seen=0; test_write_seen=0; test_exit_seen=0; test_yield_seen=0;
}
int editek_syscall_test_passed(void) {
    return test_pid_seen && test_write_seen && test_yield_seen && test_exit_seen;
}
