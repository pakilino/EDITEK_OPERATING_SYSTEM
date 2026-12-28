#include "syscall.h"
#include "address_space.h"
#include "paging.h"
#include "scheduler.h"
#include "vfs.h"
#include "window_manager.h"
#include <stddef.h>
#include <stdint.h>

#define EDITEK_USER_TOP 0x0000800000000000ULL
#define EDITEK_USER_CODE_SIZE 4096u
#define EDITEK_USER_WRITE_MAX 128u
#define EDITEK_USER_IO_MAX 512u
#define EDITEK_USER_PATH_MAX 256u
#define EDITEK_PAGE_MASK 0x000ffffffffff000ULL

_Static_assert(sizeof(editek_dirent_t) == 32u,
               "EDITEK directory entry ABI must remain 32 bytes");

extern void boot_diag(const char *message);
extern const uint8_t editek_user_test_start[];
extern const uint8_t editek_user_test_end[];
extern int scheduler_exit_current(int32_t code);

static volatile uint32_t test_pid_seen;
static volatile uint32_t test_yield_seen;
static volatile uint32_t test_user_heap_seen;
static volatile uint32_t test_write_seen;
static volatile uint32_t test_exit_seen;
static volatile uint32_t test_open_seen;
static volatile uint32_t test_read_seen;
static volatile uint32_t test_close_seen;
static volatile uint32_t test_write_file_seen;
static volatile uint32_t test_create_seen;
static volatile uint32_t test_create_required;
static volatile uint32_t test_readdir_seen;
static volatile uint32_t test_directory_required;
static volatile uint32_t test_mkdir_seen;
static volatile uint32_t test_mkdir_required;
static volatile uint32_t test_remove_seen;
static volatile uint32_t test_remove_required;
static volatile uint32_t test_seek_seen;
static volatile uint32_t test_truncate_seen;
static volatile uint32_t test_rename_seen;
static volatile uint32_t test_rename_required;
static volatile uint32_t test_copy_seen;
static volatile uint32_t test_copy_required;
static volatile uint32_t test_window_seen;
static volatile uint32_t test_window_event_copy_failure_seen;
static volatile uint32_t test_window_event_seen;
static volatile uint32_t test_window_required;
static volatile uint32_t test_clipboard_set_seen;
static volatile uint32_t test_clipboard_get_seen;
static volatile uint32_t test_file_required;
static uint8_t system_clipboard[512];
static size_t system_clipboard_length;

#ifdef EDITEK_QEMU_STORAGE_TEST
size_t editek_syscall_test_clipboard_snapshot(uint8_t *buffer,
                                               size_t capacity) {
    if (!buffer && capacity) return 0;
    size_t length = system_clipboard_length;
    size_t copied = length > capacity ? capacity : length;
    for (size_t i = 0; i < copied; ++i)
        buffer[i] = system_clipboard[i];
    return length;
}
#endif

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


static int copy_to_user(editek_process_t *process, uint64_t destination,
                        const uint8_t *source, size_t length) {
    if (!source || !length || !user_range_readable(process, destination, length))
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

static int process_has_capability(const editek_process_t *process,
                                    uint32_t capability) {
    return editek_process_has_capability(process, capability);
}

static editek_file_descriptor_t *find_file_descriptor(
    editek_process_t *process, uint64_t descriptor) {
    if (!process || descriptor < EDI_PROCESS_FD_BASE ||
        descriptor >= EDI_PROCESS_FD_BASE + EDI_PROCESS_FD_MAX)
        return 0;
    editek_file_descriptor_t *file =
        &process->file_descriptors[descriptor - EDI_PROCESS_FD_BASE];
    return file->node >= 0 ? file : 0;
}

static int resolve_parent_and_name(const char *path, int *parent_out,
                                     char name[VFS_NAME_MAX + 1u]) {
    if (!path || !parent_out || !name || path[0] != '/') return 0;
    size_t length = 0;
    while (length < EDITEK_USER_PATH_MAX && path[length]) ++length;
    if (length < 2u || length >= EDITEK_USER_PATH_MAX ||
        path[length - 1u] == '/') return 0;

    size_t name_start = length;
    while (name_start && path[name_start - 1u] != '/') --name_start;
    if (!name_start) return 0;
    size_t name_length = length - name_start;
    if (!name_length || name_length > VFS_NAME_MAX ||
        (name_length == 1u && path[name_start] == '.') ||
        (name_length == 2u && path[name_start] == '.' &&
         path[name_start + 1u] == '.')) return 0;

    size_t parent_length = name_start - 1u;
    if (name_start > 1u && path[name_start - 2u] == '/') return 0;
    char parent_path[EDITEK_USER_PATH_MAX];
    if (!parent_length) {
        parent_path[0] = '/';
        parent_path[1] = 0;
    } else {
        for (size_t i = 0; i < parent_length; ++i)
            parent_path[i] = path[i];
        parent_path[parent_length] = 0;
    }
    for (size_t i = 0; i < name_length; ++i)
        name[i] = path[name_start + i];
    name[name_length] = 0;

    int parent = vfs_find_path(parent_path);
    const vfs_node_t *directory = vfs_get(parent);
    if (!directory || directory->type != VFS_DIRECTORY) return 0;
    *parent_out = parent;
    return 1;
}

static int create_node_for_path(const char *path, vfs_type_t type) {
    int parent = -1;
    char name[VFS_NAME_MAX + 1u];
    if (!resolve_parent_and_name(path, &parent, name)) return -1;
    if (type == VFS_FILE) return vfs_create_file(parent, name, "");
    if (type == VFS_DIRECTORY) return vfs_create_directory(parent, name);
    return -1;
}

static int64_t syscall_open(editek_process_t *process,
                            uint64_t path_address, uint64_t flags) {
    if (flags == EDITEK_OPEN_DIRECTORY) {
        if (!process || !process_has_capability(process,
                EDI_PROCESS_CAP_FILE_READ)) return -1;
        size_t directory_slot = 0;
        while (directory_slot < EDI_PROCESS_FD_MAX &&
               process->file_descriptors[directory_slot].node >= 0)
            ++directory_slot;
        if (directory_slot == EDI_PROCESS_FD_MAX) return -24;
        char directory_path[EDITEK_USER_PATH_MAX];
        if (!copy_user_string(process, path_address, directory_path,
                              sizeof(directory_path)) ||
            !editek_process_path_allowed(process, directory_path)) return -1;
        int directory_node = vfs_find_path(directory_path);
        const vfs_node_t *directory = vfs_get(directory_node);
        if (!directory || directory->type != VFS_DIRECTORY) return -1;
        editek_file_descriptor_t *file =
            &process->file_descriptors[directory_slot];
        file->node = directory_node;
        file->flags = EDI_FD_DIRECTORY;
        file->offset = 0;
        test_open_seen = 1;
        return (int64_t)(EDI_PROCESS_FD_BASE + directory_slot);
    }

    uint64_t access_flags = flags & (EDITEK_OPEN_READ | EDITEK_OPEN_WRITE);
    if (!process || !access_flags ||
        ((access_flags & EDITEK_OPEN_READ) &&
         !process_has_capability(process, EDI_PROCESS_CAP_FILE_READ)) ||
        ((access_flags & EDITEK_OPEN_WRITE) &&
         !process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE)) ||
        ((flags & EDITEK_OPEN_CREATE) &&
         !process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE)) ||
        (flags & ~(EDITEK_OPEN_READ | EDITEK_OPEN_WRITE | EDITEK_OPEN_CREATE)) ||
        ((flags & EDITEK_OPEN_CREATE) && !(access_flags & EDITEK_OPEN_WRITE)))
        return -1;

    size_t slot = 0;
    while (slot < EDI_PROCESS_FD_MAX &&
           process->file_descriptors[slot].node >= 0) ++slot;
    if (slot == EDI_PROCESS_FD_MAX) return -24; /* EMFILE */

    char path[EDITEK_USER_PATH_MAX];
    if (!copy_user_string(process, path_address, path, sizeof(path)) ||
        !editek_process_path_allowed(process, path))
        return -1;
    int node = vfs_find_path(path);
    if (node < 0 && (flags & EDITEK_OPEN_CREATE)) {
        node = create_node_for_path(path, VFS_FILE);
        if (node >= 0) test_create_seen = 1;
    }
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || entry->type != VFS_FILE) return -1;

    editek_file_descriptor_t *file = &process->file_descriptors[slot];
    file->node = node;
    file->flags = (uint32_t)access_flags;
    file->offset = 0;
    test_open_seen = 1;
    return (int64_t)(EDI_PROCESS_FD_BASE + slot);
}

static int64_t syscall_read(editek_process_t *process, uint64_t descriptor,
                            uint64_t user_buffer, uint64_t length) {
    editek_file_descriptor_t *file =
        find_file_descriptor(process, descriptor);
    if (!file || !(file->flags & EDI_FD_READ) ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_READ) ||
        length > EDITEK_USER_IO_MAX)
        return -1;
    if (!length) return 0;
    uint8_t buffer[EDITEK_USER_IO_MAX];
    size_t read = vfs_read_binary_file(file->node, file->offset,
                                       buffer, (size_t)length);
    if (read && !copy_to_user(process, user_buffer, buffer, read))
        return -1;
    file->offset += read;
    if (read) test_read_seen = 1;
    return (int64_t)read;
}

static int64_t syscall_write_file(editek_process_t *process,
                                   uint64_t descriptor,
                                   uint64_t user_buffer,
                                   uint64_t length) {
    editek_file_descriptor_t *file =
        find_file_descriptor(process, descriptor);
    if (!file || !(file->flags & EDI_FD_WRITE) ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE) ||
        length > EDITEK_USER_IO_MAX)
        return -1;
    if (!length) return 0;
    uint8_t buffer[EDITEK_USER_IO_MAX];
    if (!copy_user_bytes(process, buffer, user_buffer, (size_t)length))
        return -1;
    size_t written = vfs_write_binary_file(file->node, file->offset,
                                           buffer, (size_t)length);
    if (written) {
        file->offset += written;
        test_write_file_seen = 1;
    }
    return (int64_t)written;
}

static int64_t syscall_mkdir(editek_process_t *process,
                            uint64_t path_address) {
    char path[EDITEK_USER_PATH_MAX];
    if (!process ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE) ||
        !copy_user_string(process, path_address, path, sizeof(path)) ||
        !editek_process_path_allowed(process, path))
        return -1;
    int directory = create_node_for_path(path, VFS_DIRECTORY);
    if (directory < 0) return -1;
    test_mkdir_seen = 1;
    return 0;
}

static int64_t syscall_remove(editek_process_t *process,
                             uint64_t path_address) {
    char path[EDITEK_USER_PATH_MAX];
    if (!process ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE) ||
        !copy_user_string(process, path_address, path, sizeof(path)) ||
        !editek_process_path_allowed(process, path))
        return -1;
    int node = vfs_find_path(path);
    if (node <= 0) return -1;
    const vfs_node_t *entry = vfs_get(node);
    if (!entry || (entry->type != VFS_FILE &&
                   entry->type != VFS_DIRECTORY)) return -1;

    editek_process_manager_t *manager = scheduler_process_manager();
    if (!manager || !manager->initialized) return -1;
    for (size_t i = 0; i < EDI_PROCESS_MAX; ++i) {
        const editek_process_t *candidate = &manager->processes[i];
        if (candidate->state == EDI_PROCESS_UNUSED) continue;
        for (size_t j = 0; j < EDI_PROCESS_FD_MAX; ++j)
            if (candidate->file_descriptors[j].node == node)
                return -16; /* EBUSY: a process still has this node open */
    }
    if (!vfs_delete(node)) return -1;
    test_remove_seen = 1;
    return 0;
}

static int64_t syscall_readdir(editek_process_t *process,
                              uint64_t descriptor,
                              uint64_t user_entry) {
    editek_file_descriptor_t *file =
        find_file_descriptor(process, descriptor);
    if (!file || file->flags != EDI_FD_DIRECTORY ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_READ)) return -1;

    int child = vfs_child_at(file->node, (size_t)file->offset);
    if (child < 0) return 0;
    const vfs_node_t *entry = vfs_get(child);
    if (!entry || (entry->type != VFS_DIRECTORY && entry->type != VFS_FILE))
        return -1;

    editek_dirent_t result = {0};
    result.type = (uint32_t)entry->type;
    size_t name_length = 0;
    while (name_length < sizeof(result.name) && entry->name[name_length])
        ++name_length;
    result.name_length = (uint8_t)name_length;
    for (size_t i = 0; i < name_length; ++i)
        result.name[i] = entry->name[i];
    if (!copy_to_user(process, user_entry, (const uint8_t *)&result,
                      sizeof(result))) return -1;

    ++file->offset;
    test_readdir_seen = 1;
    return 1;
}

static int64_t syscall_copy_file(editek_process_t *process,
                                 uint64_t source_path_address,
                                 uint64_t destination_path_address) {
    char source_path[EDITEK_USER_PATH_MAX];
    char destination_path[EDITEK_USER_PATH_MAX];
    if (!process ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_READ) ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE) ||
        !copy_user_string(process, source_path_address, source_path,
                          sizeof(source_path)) ||
        !copy_user_string(process, destination_path_address,
                          destination_path, sizeof(destination_path)) ||
        !editek_process_path_allowed(process, source_path) ||
        !editek_process_path_allowed(process, destination_path))
        return -1;
    int source = vfs_find_path(source_path);
    if (source <= 0) return -1;
    int destination_parent = -1;
    char destination_name[VFS_NAME_MAX + 1u];
    if (!resolve_parent_and_name(destination_path, &destination_parent,
                                 destination_name)) return -1;
    int copied = vfs_copy_file(source, destination_parent, destination_name);
    if (copied < 0) return -1;
    test_copy_seen = 1;
    return 0;
}

static int64_t syscall_window_create(editek_process_t *process,
                                    uint64_t title_address,
                                    uint64_t width, uint64_t height) {
    char title[EDITEK_WINDOW_TITLE_MAX];
    if (!process || !process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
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
    if (!process || !process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX ||
        !copy_user_bytes(process, (uint8_t *)&rect, rect_address,
                         sizeof(rect))) return -1;
    return editek_window_fill_rect(process->pid, (int)handle, &rect) ? 0 : -1;
}

static int64_t syscall_window_draw_text(editek_process_t *process,
                                        uint64_t handle,
                                        uint64_t text_args_address) {
    editek_window_text_t args;
    char text[EDITEK_WINDOW_TEXT_MAX];
    if (!process || !process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX ||
        !copy_user_bytes(process, (uint8_t *)&args, text_args_address,
                         sizeof(args)) ||
        !copy_user_string(process, (uint64_t)(uintptr_t)args.text, text,
                          sizeof(text))) return -1;
    return editek_window_draw_text(process->pid, (int)handle,
                                   args.x, args.y, text, args.color) ? 0 : -1;
}

static int64_t syscall_window_present(editek_process_t *process,
                                      uint64_t handle) {
    if (!process || !process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX ||
        !editek_window_present(process->pid, (int)handle)) return -1;
    test_window_seen = 1;
    return 0;
}

static int64_t syscall_window_close(editek_process_t *process,
                                    uint64_t handle) {
    if (!process || !process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX) return -1;
    return editek_window_close(process->pid, (int)handle) ? 0 : -1;
}

static int64_t syscall_window_poll_event(editek_process_t *process,
                                         uint64_t handle,
                                         uint64_t event_address) {
    if (!process || !process_has_capability(process, EDI_PROCESS_CAP_WINDOW) ||
        handle > INT32_MAX) return -1;
    editek_window_event_t event;
    int result = editek_window_peek_event(process->pid, (int)handle, &event);
    if (result <= 0) return result;
    if (!copy_to_user(process, event_address,
                      (const uint8_t *)&event, sizeof(event))) {
        if (event.type == EDITEK_WINDOW_EVENT_FOCUS)
            test_window_event_copy_failure_seen = 1;
        return -1;
    }
    if (!editek_window_consume_event(process->pid, (int)handle)) return -1;
    if (event.type == EDITEK_WINDOW_EVENT_FOCUS &&
        test_window_event_copy_failure_seen)
        test_window_event_seen = 1;
    return 1;
}

static int64_t syscall_clipboard_set(editek_process_t *process,
                                     uint64_t source, uint64_t length) {
    if (!process ||
        !process_has_capability(process, EDI_PROCESS_CAP_CLIPBOARD_WRITE) ||
        length > sizeof(system_clipboard)) return -1;
    uint8_t buffer[sizeof(system_clipboard)];
    if (length && !copy_user_bytes(process, buffer, source, (size_t)length))
        return -1;
    for (size_t i = 0; i < (size_t)length; ++i)
        system_clipboard[i] = buffer[i];
    system_clipboard_length = (size_t)length;
    test_clipboard_set_seen = 1;
    return (int64_t)length;
}

static int64_t syscall_clipboard_get(editek_process_t *process,
                                     uint64_t destination, uint64_t capacity) {
    if (!process ||
        !process_has_capability(process, EDI_PROCESS_CAP_CLIPBOARD_READ))
        return -1;
    size_t length = system_clipboard_length;
    if (length > capacity) length = (size_t)capacity;
    if (!length) return 0;
    if (!copy_to_user(process, destination, system_clipboard, length))
        return -1;
    test_clipboard_get_seen = 1;
    return (int64_t)length;
}

static int64_t syscall_brk(editek_process_t *process, uint64_t requested) {
    if (!process || !process->address_space.initialized ||
        !process->user_heap_base ||
        process->user_heap_break < process->user_heap_base ||
        process->user_heap_limit <= process->user_heap_base)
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
    test_user_heap_seen = 1;
    return (int64_t)requested;
}

static int64_t syscall_rename(editek_process_t *process,
                             uint64_t old_path_address,
                             uint64_t new_path_address) {
    char old_path[EDITEK_USER_PATH_MAX];
    char new_path[EDITEK_USER_PATH_MAX];
    if (!process ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE) ||
        !copy_user_string(process, old_path_address, old_path,
                          sizeof(old_path)) ||
        !copy_user_string(process, new_path_address, new_path,
                          sizeof(new_path)) ||
        !editek_process_path_allowed(process, old_path) ||
        !editek_process_path_allowed(process, new_path)) return -1;
    int node = vfs_find_path(old_path);
    if (node <= 0) return -1;
    int new_parent = -1;
    char new_name[VFS_NAME_MAX + 1u];
    if (!resolve_parent_and_name(new_path, &new_parent, new_name) ||
        !vfs_move_rename(node, new_parent, new_name)) return -1;
    test_rename_seen = 1;
    return 0;
}

static int64_t syscall_seek(editek_process_t *process,
                           uint64_t descriptor, uint64_t offset) {
    editek_file_descriptor_t *file =
        find_file_descriptor(process, descriptor);
    if (!file || file->flags == EDI_FD_DIRECTORY ||
        !(file->flags & (EDI_FD_READ | EDI_FD_WRITE))) return -1;
    uint64_t size = 0;
    if (!vfs_file_size(file->node, &size) || offset > size) return -1;
    file->offset = offset;
    test_seek_seen = 1;
    return (int64_t)offset;
}

static int64_t syscall_truncate(editek_process_t *process,
                                uint64_t descriptor, uint64_t new_size) {
    editek_file_descriptor_t *file =
        find_file_descriptor(process, descriptor);
    if (!file || file->flags == EDI_FD_DIRECTORY ||
        !(file->flags & EDI_FD_WRITE) ||
        !process_has_capability(process, EDI_PROCESS_CAP_FILE_WRITE)) return -1;
    if (!vfs_truncate_file(file->node, new_size)) return -1;
    if (file->offset > new_size) file->offset = new_size;
    test_truncate_seen = 1;
    return 0;
}

static int64_t syscall_close(editek_process_t *process,
                             uint64_t descriptor) {
    editek_file_descriptor_t *file =
        find_file_descriptor(process, descriptor);
    if (!file) return -1;
    file->node = -1;
    file->flags = 0;
    file->offset = 0;
    test_close_seen = 1;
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
    if(number==EDITEK_SYS_YIELD) {
        test_yield_seen=1;
        scheduler_yield();
        frame->rax=0;
        return;
    }
    if(number==EDITEK_SYS_BRK) {
        frame->rax=(uint64_t)syscall_brk(process,frame->rdi);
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
    if(number==EDITEK_SYS_EXIT) {
        if(process && frame->rdi==0 && test_pid_seen && test_write_seen)
            test_exit_seen=1;
        if (process) editek_window_close_process(process->pid);
        (void)scheduler_exit_current((int32_t)frame->rdi);
        for(;;) __asm__ volatile("cli; hlt");
    }
    if(number==EDITEK_SYS_OPEN) {
        frame->rax=(uint64_t)syscall_open(process,frame->rdi,frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_READ) {
        frame->rax=(uint64_t)syscall_read(process,frame->rdi,frame->rsi,
                                          frame->rdx);
        return;
    }
    if(number==EDITEK_SYS_CLOSE) {
        frame->rax=(uint64_t)syscall_close(process,frame->rdi);
        return;
    }
    if(number==EDITEK_SYS_READDIR) {
        frame->rax=(uint64_t)syscall_readdir(process,frame->rdi,frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_MKDIR) {
        frame->rax=(uint64_t)syscall_mkdir(process,frame->rdi);
        return;
    }
    if(number==EDITEK_SYS_REMOVE) {
        frame->rax=(uint64_t)syscall_remove(process,frame->rdi);
        return;
    }
    if(number==EDITEK_SYS_SEEK) {
        frame->rax=(uint64_t)syscall_seek(process,frame->rdi,frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_TRUNCATE) {
        frame->rax=(uint64_t)syscall_truncate(process,frame->rdi,frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_RENAME) {
        frame->rax=(uint64_t)syscall_rename(process,frame->rdi,frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_COPY_FILE) {
        frame->rax=(uint64_t)syscall_copy_file(process,frame->rdi,frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_CREATE) {
        frame->rax=(uint64_t)syscall_window_create(process,frame->rdi,
                                                   frame->rsi,frame->rdx);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_FILL_RECT) {
        frame->rax=(uint64_t)syscall_window_fill_rect(process,frame->rdi,
                                                      frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_DRAW_TEXT) {
        frame->rax=(uint64_t)syscall_window_draw_text(process,frame->rdi,
                                                      frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_PRESENT) {
        frame->rax=(uint64_t)syscall_window_present(process,frame->rdi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_CLOSE) {
        frame->rax=(uint64_t)syscall_window_close(process,frame->rdi);
        return;
    }
    if(number==EDITEK_SYS_WINDOW_POLL_EVENT) {
        frame->rax=(uint64_t)syscall_window_poll_event(process,frame->rdi,
                                                       frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_CLIPBOARD_SET) {
        frame->rax=(uint64_t)syscall_clipboard_set(process,frame->rdi,
                                                   frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_CLIPBOARD_GET) {
        frame->rax=(uint64_t)syscall_clipboard_get(process,frame->rdi,
                                                   frame->rsi);
        return;
    }
    if(number==EDITEK_SYS_WRITE_FILE) {
        frame->rax=(uint64_t)syscall_write_file(process,frame->rdi,
                                                frame->rsi,frame->rdx);
        return;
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
    test_pid_seen=0; test_yield_seen=0; test_user_heap_seen=0; test_write_seen=0; test_exit_seen=0;
    test_open_seen=0; test_read_seen=0; test_close_seen=0;
    test_write_file_seen=0; test_create_seen=0;
    test_file_required=0; test_create_required=0;
    test_readdir_seen=0; test_directory_required=0;
    test_mkdir_seen=0; test_mkdir_required=0;
    test_remove_seen=0; test_remove_required=0;
    test_seek_seen=0; test_truncate_seen=0;
    test_rename_seen=0; test_rename_required=0;
    test_copy_seen=0; test_copy_required=0;
    test_window_seen=0; test_window_event_copy_failure_seen=0;
    test_window_event_seen=0; test_window_required=0;
    test_clipboard_set_seen=0; test_clipboard_get_seen=0;
    system_clipboard_length=0;
}
void editek_syscall_test_require_file(int required) {
    test_file_required = required != 0;
}
void editek_syscall_test_require_create(int required) {
    test_create_required = required != 0;
}
void editek_syscall_test_require_directory(int required) {
    test_directory_required = required != 0;
}
void editek_syscall_test_require_mkdir(int required) {
    test_mkdir_required = required != 0;
}
void editek_syscall_test_require_remove(int required) {
    test_remove_required = required != 0;
}
void editek_syscall_test_require_rename(int required) {
    test_rename_required = required != 0;
}
void editek_syscall_test_require_copy(int required) {
    test_copy_required = required != 0;
}
void editek_syscall_test_require_window(int required) {
    test_window_required = required != 0;
}
uint32_t editek_syscall_test_status(void) {
    uint32_t status = 0;
    if (!test_pid_seen) status |= 0x0001u;
    if (!test_yield_seen) status |= 0x0002u;
    if (!test_user_heap_seen) status |= 0x0004u;
    if (!test_write_seen) status |= 0x0008u;
    if (!test_exit_seen) status |= 0x0010u;
    if (test_file_required &&
        !(test_open_seen && test_read_seen && test_write_file_seen &&
          test_close_seen && test_seek_seen && test_truncate_seen))
        status |= 0x0020u;
    if (test_create_required && !test_create_seen) status |= 0x0040u;
    if (test_directory_required && !test_readdir_seen) status |= 0x0080u;
    if (test_mkdir_required && !test_mkdir_seen) status |= 0x0100u;
    if (test_remove_required && !test_remove_seen) status |= 0x0200u;
    if (test_rename_required && !test_rename_seen) status |= 0x0400u;
    if (test_copy_required && !test_copy_seen) status |= 0x0800u;
    if (test_window_required) {
        if (!test_window_seen) status |= 0x1000u;
        if (!test_window_event_copy_failure_seen) status |= 0x2000u;
        if (!test_window_event_seen) status |= 0x4000u;
        if (!test_clipboard_set_seen) status |= 0x8000u;
        if (!test_clipboard_get_seen) status |= 0x10000u;
    }
    return status;
}

int editek_syscall_test_passed(void) {
    return editek_syscall_test_status() == 0;
}
