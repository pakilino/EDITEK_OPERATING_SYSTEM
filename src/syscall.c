#include "syscall.h"
#include "address_space.h"
#include "paging.h"
#include "scheduler.h"
#include "app_window_manager.h"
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
static volatile uint32_t test_window_seen;
static volatile uint32_t test_window_required;
static uint8_t system_clipboard[EDITEK_CLIPBOARD_MAX];
static size_t system_clipboard_length;
static volatile uint32_t system_clipboard_lock;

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

static int user_range_writable(editek_process_t *process,
                                 uint64_t address, size_t length) {
    if (!process || !length || address >= EDITEK_USER_TOP ||
        (uint64_t)length > EDITEK_USER_TOP - address)
        return 0;
    for (size_t i = 0; i < length; ++i) {
        uint64_t physical = 0, flags = 0;
        if (!editek_as_translate(&process->address_space, address + i,
                                 &physical, &flags) ||
            !(flags & VMM_PAGE_USER) || !(flags & VMM_PAGE_WRITABLE))
            return 0;
    }
    return 1;
}

static int copy_to_user_bytes(editek_process_t *process, uint64_t destination,
                              const uint8_t *source, size_t length) {
    if (!source || !user_range_writable(process, destination, length))
        return 0;
    for (size_t i = 0; i < length; ++i) {
        uint64_t physical = 0, flags = 0;
        if (!editek_as_translate(&process->address_space, destination + i,
                                 &physical, &flags) ||
            !(flags & VMM_PAGE_USER) || !(flags & VMM_PAGE_WRITABLE))
            return 0;
        void *(*map)(void *, uint64_t) =
            process->address_space.vmm.phys_to_virt;
        if (!map) return 0;
        uint8_t *mapped = (uint8_t *)map(
            process->address_space.vmm.context,
            physical & EDITEK_PAGE_MASK);
        if (!mapped) return 0;
        mapped[physical & (VMM_PAGE_SIZE - 1u)] = source[i];
    }
    return 1;
}

/* This kernel currently schedules threads on one CPU. Keep the clipboard
   critical section non-preemptible: otherwise a timer can switch to a thread
   that spins on this lock while the owner is suspended on the same CPU. */
static uint64_t clipboard_acquire(void) {
    uint64_t interrupt_flags = 0;
#ifndef EDITEK_HOST_TEST
    __asm__ volatile("pushfq; popq %0; cli"
                     : "=r"(interrupt_flags) :: "memory");
#endif
    while (__sync_lock_test_and_set(&system_clipboard_lock, 1u))
        __asm__ volatile("pause");
    return interrupt_flags;
}

static void clipboard_release(uint64_t interrupt_flags) {
    __sync_lock_release(&system_clipboard_lock);
#ifndef EDITEK_HOST_TEST
    if (interrupt_flags & (1ULL << 9))
        __asm__ volatile("sti" ::: "memory");
#else
    (void)interrupt_flags;
#endif
}

static int64_t syscall_clipboard_set(editek_process_t *process,
                                     uint64_t source, uint64_t length) {
    if (!process ||
        !editek_process_has_capability(process, EDI_PROCESS_CAP_CLIPBOARD_WRITE) ||
        length > EDITEK_CLIPBOARD_MAX || (length && !source))
        return -1;

    uint8_t incoming[EDITEK_CLIPBOARD_MAX];
    if (length && !copy_user_bytes(process, incoming, source, (size_t)length))
        return -1;

    uint64_t interrupt_flags = clipboard_acquire();
    for (size_t i = 0; i < EDITEK_CLIPBOARD_MAX; ++i)
        system_clipboard[i] = i < (size_t)length ? incoming[i] : 0;
    system_clipboard_length = (size_t)length;
    clipboard_release(interrupt_flags);
    return (int64_t)length;
}

static int64_t syscall_clipboard_get(editek_process_t *process,
                                     uint64_t destination, uint64_t capacity) {
    if (!process ||
        !editek_process_has_capability(process, EDI_PROCESS_CAP_CLIPBOARD_READ) ||
        capacity > EDITEK_CLIPBOARD_MAX || (capacity && !destination))
        return -1;

    uint8_t snapshot[EDITEK_CLIPBOARD_MAX];
    uint64_t interrupt_flags = clipboard_acquire();
    size_t count = system_clipboard_length;
    if (count > (size_t)capacity) count = (size_t)capacity;
    for (size_t i = 0; i < count; ++i) snapshot[i] = system_clipboard[i];
    clipboard_release(interrupt_flags);
    if (count && !copy_to_user_bytes(process, destination, snapshot, count))
        return -1;
    return (int64_t)count;
}

static int copy_user_string(editek_process_t *process, uint64_t source,
                            char *destination, size_t capacity) {
    if (!destination || !capacity) return 0;
    for (size_t i = 0; i < capacity; ++i) {
        if (source > UINT64_MAX - i ||
            !copy_user_bytes(process, (uint8_t *)&destination[i],
                             source + i, 1u))
            return 0;
        if (!destination[i]) return 1;
    }
    destination[capacity - 1u] = 0;
    return 0;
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

static int64_t syscall_window_create(editek_process_t *process,
                                      uint64_t title_address,
                                      uint64_t width, uint64_t height) {
    char title[EDITEK_WINDOW_TITLE_MAX];
    if (!process ||
        !editek_process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        width > UINT32_MAX || height > UINT32_MAX ||
        !copy_user_string(process, title_address, title, sizeof(title)))
        return -1;
    return editek_window_create(process->pid, title,
                                (uint32_t)width, (uint32_t)height);
}

static int64_t syscall_window_fill_rect(editek_process_t *process,
                                        uint64_t handle,
                                        uint64_t rect_address) {
    editek_window_rect_t rect;
    if (!process ||
        !editek_process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX ||
        !copy_user_bytes(process, (uint8_t *)&rect, rect_address,
                         sizeof(rect)))
        return -1;
    return editek_window_fill_rect(process->pid, (int)handle, &rect) ? 0 : -1;
}

static int64_t syscall_window_draw_text(editek_process_t *process,
                                        uint64_t handle,
                                        uint64_t text_args_address) {
    editek_window_text_t args;
    char text[EDITEK_WINDOW_TEXT_MAX];
    if (!process ||
        !editek_process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX ||
        !copy_user_bytes(process, (uint8_t *)&args, text_args_address,
                         sizeof(args)) ||
        !copy_user_string(process, (uint64_t)(uintptr_t)args.text,
                          text, sizeof(text)))
        return -1;
    return editek_window_draw_text(process->pid, (int)handle,
                                   args.x, args.y, text, args.color) ? 0 : -1;
}

static int64_t syscall_window_present(editek_process_t *process,
                                      uint64_t handle) {
    if (!process ||
        !editek_process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX ||
        !editek_window_present(process->pid, (int)handle))
        return -1;
    test_window_seen = 1;
    return 0;
}

static int64_t syscall_window_poll_event(editek_process_t *process,
                                            uint64_t handle,
                                            uint64_t event_address) {
    editek_window_event_t event;
    if (!process ||
        !editek_process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX ||
        !user_range_writable(process, event_address, sizeof(event)))
        return -1;
    int result = editek_window_poll_event(process->pid, (int)handle, &event);
    if (result <= 0) return result;
    return copy_to_user_bytes(process, event_address,
                              (const uint8_t *)&event, sizeof(event)) ? 1 : -1;
}

static int64_t syscall_window_close(editek_process_t *process,
                                    uint64_t handle) {
    if (!process ||
        !editek_process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX) return -1;
    return editek_window_close(process->pid, (int)handle) ? 0 : -1;
}

static int64_t syscall_brk(editek_process_t *process, uint64_t requested) {
    if (!process || !process->address_space.initialized ||
        !process->user_heap_base ||
        process->user_heap_base >= EDITEK_USER_TOP ||
        process->user_heap_break < process->user_heap_base ||
        process->user_heap_break > process->user_heap_limit ||
        process->user_heap_limit <= process->user_heap_base ||
        process->user_heap_limit >= EDITEK_USER_TOP ||
        (process->user_heap_base & (VMM_PAGE_SIZE - 1u)) ||
        (process->user_heap_limit & (VMM_PAGE_SIZE - 1u)))
        return -1;
    if (!requested) return (int64_t)process->user_heap_break;
    if (requested < process->user_heap_base ||
        requested > process->user_heap_limit)
        return -1;

    uint64_t old_end = (process->user_heap_break + VMM_PAGE_SIZE - 1u) &
                       ~(VMM_PAGE_SIZE - 1u);
    uint64_t new_end = (requested + VMM_PAGE_SIZE - 1u) &
                       ~(VMM_PAGE_SIZE - 1u);
    if (new_end > old_end) {
        uint64_t address = old_end;
        for (; address < new_end; address += VMM_PAGE_SIZE) {
            if (!editek_as_map_owned(&process->address_space, address,
                    VMM_PAGE_USER | VMM_PAGE_WRITABLE | VMM_PAGE_NO_EXEC)) {
                while (address > old_end) {
                    address -= VMM_PAGE_SIZE;
                    (void)editek_as_unmap_owned(&process->address_space,
                                                address);
                }
                return -1;
            }
        }
    } else if (new_end < old_end) {
        for (uint64_t address = new_end; address < old_end;
             address += VMM_PAGE_SIZE) {
            uint64_t physical = 0, flags = 0;
            if (!editek_as_translate(&process->address_space, address,
                                     &physical, &flags) ||
                !(flags & VMM_PAGE_USER))
                return -1;
        }
        for (uint64_t address = new_end; address < old_end;
             address += VMM_PAGE_SIZE) {
            if (!editek_as_unmap_owned(&process->address_space, address))
                return -1;
        }
    }
    process->user_heap_break = requested;
    return (int64_t)requested;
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
    if (process->termination_requested) {
        editek_window_close_process(process->pid);
        (void)scheduler_exit_current(process->exit_code);
        for (;;) __asm__ volatile("cli; hlt");
    }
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
    if(number==EDITEK_SYS_BRK) {
        frame->rax=(uint64_t)syscall_brk(process,frame->rdi);
        return;
    }
    if (number == EDITEK_SYS_FILE_READ) {
        char name[VFS_NAME_MAX + 1u];
        uint8_t buffer[EDITEK_SYS_FILE_IO_MAX];
        uint64_t capacity = frame->rdx;
        size_t bytes_read = 0;
        if (!process ||
            !editek_process_has_capability(process, EDI_PROCESS_CAP_FILE_READ) ||
            !capacity || capacity > EDITEK_SYS_FILE_IO_MAX ||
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
        if (!process ||
            !editek_process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE) ||
            !length || length > EDITEK_SYS_FILE_IO_MAX ||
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
            !editek_process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE) ||
            !copy_user_string(process, frame->rdi, name, sizeof(name)) ||
            !editek_app_file_delete(process->name, name)) {
            frame->rax = (uint64_t)(int64_t)-1;
            return;
        }
        frame->rax = 0;
        return;
    }
    if (number == EDITEK_SYS_FILE_LIST) {
        editek_app_file_entry_t entries[EDITEK_SYS_FILE_LIST_MAX];
        size_t entry_count = 0;
        uint64_t capacity = frame->rsi;
        if (!process ||
            !editek_process_has_capability(process, EDI_PROCESS_CAP_FILE_READ) ||
            !frame->rdi || !capacity ||
            capacity > EDITEK_SYS_FILE_LIST_MAX ||
            !editek_app_file_list(process->name, entries,
                                  (size_t)capacity, &entry_count) ||
            (entry_count && !copy_to_user_bytes(
                process, frame->rdi, (const uint8_t *)entries,
                entry_count * sizeof(entries[0])))) {
            frame->rax = (uint64_t)(int64_t)-1;
            return;
        }
        frame->rax = entry_count;
        return;
    }
    if (number == EDITEK_SYS_CLIPBOARD_SET) {
        frame->rax = (uint64_t)syscall_clipboard_set(
            process, frame->rdi, frame->rsi);
        return;
    }
    if (number == EDITEK_SYS_CLIPBOARD_GET) {
        frame->rax = (uint64_t)syscall_clipboard_get(
            process, frame->rdi, frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_CREATE) {
        frame->rax=(uint64_t)syscall_window_create(process, frame->rdi,
                                                   frame->rsi, frame->rdx);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_FILL_RECT) {
        frame->rax=(uint64_t)syscall_window_fill_rect(process, frame->rdi,
                                                      frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_DRAW_TEXT) {
        frame->rax=(uint64_t)syscall_window_draw_text(process, frame->rdi,
                                                      frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_PRESENT) {
        frame->rax=(uint64_t)syscall_window_present(process, frame->rdi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_CLOSE) {
        frame->rax=(uint64_t)syscall_window_close(process, frame->rdi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_POLL_EVENT) {
        frame->rax=(uint64_t)syscall_window_poll_event(process, frame->rdi,
                                                       frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_EXIT) {
        if(process && frame->rdi==0 && test_pid_seen && test_write_seen &&
           test_yield_seen && test_window_seen)
            test_exit_seen=1;
        if (process) editek_window_close_process(process->pid);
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
       !editek_as_map_owned(&process->address_space,code_address,VMM_PAGE_USER))
        return 0;
    uint64_t stack_address=stack_top-VMM_PAGE_SIZE;
    if(!editek_as_map_owned(&process->address_space,stack_address,
                            VMM_PAGE_USER|VMM_PAGE_WRITABLE)) {
        (void)editek_as_unmap_owned(&process->address_space,code_address);
        return 0;
    }
    uint64_t physical=0,flags=0;
    if(!editek_as_translate(&process->address_space,code_address,&physical,&flags) ||
       !(flags&VMM_PAGE_USER)) {
        (void)editek_as_unmap_owned(&process->address_space,stack_address);
        (void)editek_as_unmap_owned(&process->address_space,code_address);
        return 0;
    }
    void *destination=process->address_space.vmm.phys_to_virt(
        process->address_space.vmm.context,physical&EDITEK_PAGE_MASK);
    if(!destination) {
        (void)editek_as_unmap_owned(&process->address_space,stack_address);
        (void)editek_as_unmap_owned(&process->address_space,code_address);
        return 0;
    }
    const uint8_t *source=editek_user_test_start;
    for(size_t i=0;i<code_size;i++) ((uint8_t *)destination)[i]=source[i];
    return 1;
}

void editek_syscall_test_reset(void) {
    test_pid_seen=0; test_write_seen=0; test_exit_seen=0; test_yield_seen=0;
    test_window_seen=0; test_window_required=0;
    uint64_t interrupt_flags = clipboard_acquire();
    system_clipboard_length=0;
    for (size_t i = 0; i < EDITEK_CLIPBOARD_MAX; ++i) system_clipboard[i]=0;
    clipboard_release(interrupt_flags);
}
void editek_syscall_test_require_window(int required) {
    test_window_required = required != 0;
}
int editek_syscall_test_passed(void) {
    return test_pid_seen && test_write_seen && test_yield_seen &&
           (!test_window_required || test_window_seen) && test_exit_seen;
}
