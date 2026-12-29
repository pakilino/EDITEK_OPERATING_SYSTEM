#include "syscall.h"
#include "address_space.h"
#include "paging.h"
#include "app_window_manager.h"
#include "vfs.h"
#include "app_data.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define USER_TOP 0x0000800000000000ULL

static editek_process_t test_process;
static uint8_t user_code_page[4096];
static uint8_t user_next_page[4096];
static uint8_t user_stack_page[4096];
static uint8_t user_data_page[4096];
static char diagnostic_output[160];
static unsigned yield_count;
static uint64_t heap_mapped_pages[32];
static size_t heap_mapped_count;
static unsigned heap_map_calls;
static unsigned heap_map_fail_on_call;
static uint64_t owned_test_mappings[4];
static size_t owned_test_mapping_count;
static uint64_t owned_test_map_fail_address;

const uint8_t editek_user_test_start[] = {0x90};
const uint8_t editek_user_test_end[] = {0x90, 0x90};

void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

static void *mock_phys_to_virt(void *context, uint64_t physical) {
    (void)context;
    if (physical == 0x400000) return user_code_page;
    if (physical == 0x401000) return user_next_page;
    if (physical == 0x700000) return user_stack_page;
    if (physical == 0x402000) return user_data_page;
    return NULL;
}

int editek_as_translate(const editek_address_space_t *space,
                        uint64_t virtual_address, uint64_t *physical_address,
                        uint64_t *flags) {
    if (!space || !space->initialized || !physical_address || !flags ||
        virtual_address >= USER_TOP ||
        (virtual_address >= 0x600000 && virtual_address < 0x601000))
        return 0;
    if (test_process.user_heap_base &&
        virtual_address >= test_process.user_heap_base &&
        virtual_address < test_process.user_heap_limit) {
        uint64_t page = virtual_address & ~(uint64_t)(VMM_PAGE_SIZE - 1u);
        int found = 0;
        for (size_t i = 0; i < heap_mapped_count; ++i)
            if (heap_mapped_pages[i] == page) found = 1;
        if (!found) return 0;
    }
    *physical_address = virtual_address;
    *flags = VMM_PAGE_USER |
        (virtual_address >= 0x401000u ? VMM_PAGE_WRITABLE : 0u);
    if (test_process.user_heap_base &&
        virtual_address >= test_process.user_heap_base &&
        virtual_address < test_process.user_heap_limit)
        *flags |= VMM_PAGE_NO_EXEC;
    return 1;
}

int editek_as_map_owned(editek_address_space_t *space,
                        uint64_t virtual_address, uint64_t flags) {
    if (!space || !space->initialized) return 0;
    if (test_process.user_heap_base &&
        virtual_address >= test_process.user_heap_base &&
        virtual_address < test_process.user_heap_limit) {
        ++heap_map_calls;
        if (heap_map_fail_on_call && heap_map_calls == heap_map_fail_on_call)
            return 0;
        if (flags != (VMM_PAGE_USER | VMM_PAGE_WRITABLE | VMM_PAGE_NO_EXEC) ||
            heap_mapped_count >= sizeof(heap_mapped_pages) / sizeof(heap_mapped_pages[0]))
            return 0;
        heap_mapped_pages[heap_mapped_count++] = virtual_address;
    } else {
        if (virtual_address == owned_test_map_fail_address ||
            owned_test_mapping_count >= sizeof(owned_test_mappings) / sizeof(owned_test_mappings[0]))
            return 0;
        owned_test_mappings[owned_test_mapping_count++] = virtual_address;
    }
    return 1;
}

int editek_as_unmap_owned(editek_address_space_t *space,
                          uint64_t virtual_address) {
    if (!space || !space->initialized) return 0;
    if (test_process.user_heap_base &&
        virtual_address >= test_process.user_heap_base &&
        virtual_address < test_process.user_heap_limit) {
        for (size_t i = 0; i < heap_mapped_count; ++i) {
            if (heap_mapped_pages[i] == virtual_address) {
                heap_mapped_pages[i] = heap_mapped_pages[--heap_mapped_count];
                return 1;
            }
        }
        return 0;
    }
    for (size_t i = 0; i < owned_test_mapping_count; ++i) {
        if (owned_test_mappings[i] == virtual_address) {
            owned_test_mappings[i] = owned_test_mappings[--owned_test_mapping_count];
            return 1;
        }
    }
    return 0;
}

editek_process_t *scheduler_current_process(void) {
    return &test_process;
}

void scheduler_yield(void) {
    ++yield_count;
}

int scheduler_exit_current(int32_t code) {
    (void)code;
    return 1;
}

void boot_diag(const char *message) {
    size_t i = 0;
    while (message && message[i] && i + 1 < sizeof(diagnostic_output)) {
        diagnostic_output[i] = message[i];
        ++i;
    }
    diagnostic_output[i] = 0;
}

static editek_syscall_frame_t valid_frame(uint64_t number) {
    editek_syscall_frame_t frame = {0};
    frame.rax = number;
    frame.rip = 0x400000;
    frame.rsp = 0x700ff0;
    frame.cs = 0x23;
    frame.ss = 0x1b;
    frame.rflags = 0x202;
    return frame;
}

int main(void) {
    memset(&test_process, 0, sizeof(test_process));
    test_process.pid = 42;
    memcpy(test_process.name, "testapp", sizeof("testapp"));
    vfs_init();
    test_process.address_space.initialized = 1;
    test_process.address_space.vmm.phys_to_virt = mock_phys_to_virt;
    memset(user_code_page, 0, sizeof(user_code_page));
    memset(user_next_page, 0, sizeof(user_next_page));
    memset(user_stack_page, 0, sizeof(user_stack_page));
    memset(user_data_page, 0, sizeof(user_data_page));
    editek_window_manager_init();
    memset(diagnostic_output, 0, sizeof(diagnostic_output));
    yield_count = 0;
    heap_mapped_count = 0;
    heap_map_calls = 0;
    heap_map_fail_on_call = 0;

    editek_syscall_test_reset();

    /* If stack mapping fails, test-image setup must release its code mapping. */
    owned_test_mapping_count = 0;
    owned_test_map_fail_address = 0x901000u;
    assert(!editek_syscall_prepare_test_image(&test_process, 0x800000u,
                                               0x902000u));
    assert(owned_test_mapping_count == 0u);
    owned_test_map_fail_address = 0;

    editek_syscall_frame_t frame = valid_frame(EDITEK_SYS_GETPID);
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 42);

    /* Optional services are denied until the package grants capabilities. */
    memcpy(user_data_page + 0x300u, "note.txt", sizeof("note.txt"));
    memcpy(user_data_page + 0x400u, "OK", 2u);
    memcpy(user_data_page + 0x600u, "No Capability", sizeof("No Capability"));
    frame = valid_frame(EDITEK_SYS_FILE_WRITE);
    frame.rdi = 0x402300u;
    frame.rsi = 0x402400u;
    frame.rdx = 2u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_FILE_LIST);
    frame.rdi = 0x402800u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_WINDOW_CREATE);
    frame.rdi = 0x402600u;
    frame.rsi = 120u;
    frame.rdx = 80u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_CLIPBOARD_SET);
    frame.rdi = 0x402700u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    frame = valid_frame(EDITEK_SYS_CLIPBOARD_GET);
    frame.rdi = 0x402800u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    test_process.capabilities = EDI_PROCESS_CAP_ALL;

    /* Clipboard writes/reads are bounded, isolated behind separate grants. */
    const char clipboard_text[] = "clipboard payload";
    memcpy(user_data_page + 0x700u, clipboard_text, sizeof(clipboard_text) - 1u);
    frame = valid_frame(EDITEK_SYS_CLIPBOARD_SET);
    frame.rdi = 0x402700u;
    frame.rsi = sizeof(clipboard_text) - 1u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == sizeof(clipboard_text) - 1u);

    frame = valid_frame(EDITEK_SYS_CLIPBOARD_GET);
    frame.rdi = 0x402800u;
    frame.rsi = 32u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == sizeof(clipboard_text) - 1u);
    assert(memcmp(user_data_page + 0x800u, clipboard_text,
                  sizeof(clipboard_text) - 1u) == 0);

    frame = valid_frame(EDITEK_SYS_CLIPBOARD_GET);
    frame.rdi = 0x402800u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 4u);
    assert(memcmp(user_data_page + 0x800u, "clip", 4u) == 0);

    frame = valid_frame(EDITEK_SYS_CLIPBOARD_SET);
    frame.rdi = USER_TOP - 1u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_CLIPBOARD_GET);
    frame.rdi = USER_TOP - 1u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_CLIPBOARD_SET);
    frame.rdi = 0x402700u;
    frame.rsi = EDITEK_CLIPBOARD_MAX + 1u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_CLIPBOARD_GET);
    frame.rdi = 0x402800u;
    frame.rsi = EDITEK_CLIPBOARD_MAX + 1u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    test_process.capabilities &= ~EDI_PROCESS_CAP_CLIPBOARD_READ;
    frame = valid_frame(EDITEK_SYS_CLIPBOARD_GET);
    frame.rdi = 0x402800u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    test_process.capabilities |= EDI_PROCESS_CAP_CLIPBOARD_READ;

    test_process.capabilities &= ~EDI_PROCESS_CAP_CLIPBOARD_WRITE;
    frame = valid_frame(EDITEK_SYS_CLIPBOARD_SET);
    frame.rdi = 0x402700u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    test_process.capabilities |= EDI_PROCESS_CAP_CLIPBOARD_WRITE;

    frame = valid_frame(EDITEK_SYS_CLIPBOARD_SET);
    frame.rdi = 0u;
    frame.rsi = 0u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0u);
    frame = valid_frame(EDITEK_SYS_CLIPBOARD_GET);
    frame.rdi = 0u;
    frame.rsi = 0u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0u);


    /* WRITE crosses a user-page boundary; both pages must be validated. */
    const char message[] = "EDITEK-HELLO";
    memcpy(user_code_page + 4088, message, 8);
    memcpy(user_next_page, message + 8, sizeof(message) - 1u - 8u);
    frame = valid_frame(EDITEK_SYS_WRITE);
    frame.rdi = 0x400ff8;
    frame.rsi = sizeof(message) - 1u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == sizeof(message) - 1u);
    assert(strcmp(diagnostic_output, message) == 0);

    frame = valid_frame(EDITEK_SYS_YIELD);
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0);
    assert(yield_count == 1);

    /* Private application files are isolated by the process identity. */
    memcpy(user_data_page + 0x300u, "note.txt", sizeof("note.txt"));
    memcpy(user_data_page + 0x400u, "OK", 2u);
    frame = valid_frame(EDITEK_SYS_FILE_WRITE);
    frame.rdi = 0x402300u;
    frame.rsi = 0x402400u;
    frame.rdx = 2u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 2u);

    /* File listing returns only this process's private directory entries. */
    frame = valid_frame(EDITEK_SYS_FILE_LIST);
    frame.rdi = 0x402600u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 1u);
    editek_app_file_entry_t listed_entry;
    memcpy(&listed_entry, user_data_page + 0x600u, sizeof(listed_entry));
    assert(strcmp(listed_entry.name, "note.txt") == 0);
    assert(listed_entry.size == 2u);

    frame = valid_frame(EDITEK_SYS_FILE_LIST);
    frame.rdi = USER_TOP - 1u;
    frame.rsi = 4u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_FILE_LIST);
    frame.rdi = 0x402600u;
    frame.rsi = EDITEK_SYS_FILE_LIST_MAX + 1u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_FILE_READ);
    frame.rdi = 0x402300u;
    frame.rsi = 0x402500u;
    frame.rdx = 16u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 2u);
    assert(user_data_page[0x500u] == 'O' &&
           user_data_page[0x501u] == 'K');

    frame = valid_frame(EDITEK_SYS_FILE_DELETE);
    frame.rdi = 0x402300u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0u);

    memcpy(user_data_page + 0x300u, "../other", sizeof("../other"));
    frame = valid_frame(EDITEK_SYS_FILE_WRITE);
    frame.rdi = 0x402300u;
    frame.rsi = 0x402400u;
    frame.rdx = 2u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    /* brk maps user-writable, non-executable pages and rolls back failures. */
    frame = valid_frame(EDITEK_SYS_BRK);
    frame.rdi = 0;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    test_process.user_heap_base = 0x500000u;
    test_process.user_heap_break = 0x500000u;
    test_process.user_heap_limit = 0x540000u;

    /* Reject corrupted heap metadata before mapping or unmapping pages. */
    test_process.user_heap_break = 0x541000u;
    frame = valid_frame(EDITEK_SYS_BRK);
    frame.rdi = 0u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    assert(heap_mapped_count == 0u);
    test_process.user_heap_break = test_process.user_heap_base;

    frame = valid_frame(EDITEK_SYS_BRK);
    frame.rdi = 0;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0x500000u);

    frame = valid_frame(EDITEK_SYS_BRK);
    frame.rdi = 0x502100u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0x502100u);
    assert(heap_mapped_count == 3u);

    frame = valid_frame(EDITEK_SYS_BRK);
    frame.rdi = 0x501000u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0x501000u);
    assert(heap_mapped_count == 1u);

    heap_map_calls = 0;
    heap_map_fail_on_call = 2u;
    frame = valid_frame(EDITEK_SYS_BRK);
    frame.rdi = 0x504000u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    assert(test_process.user_heap_break == 0x501000u);
    assert(heap_mapped_count == 1u);

    heap_map_fail_on_call = 0;
    frame = valid_frame(EDITEK_SYS_BRK);
    frame.rdi = 0x540001u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_BRK);
    frame.rdi = 0x500000u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0x500000u);
    assert(heap_mapped_count == 0u);

    frame = valid_frame(EDITEK_SYS_WRITE);
    frame.rdi = USER_TOP - 1u;
    frame.rsi = 4;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_WRITE);
    frame.rdi = 0x400000;
    frame.rsi = 129;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    /* Reject malformed user return stacks before dispatching any syscall. */
    frame = valid_frame(EDITEK_SYS_GETPID);
    frame.rsp = 0;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_GETPID);
    frame.rsp = USER_TOP;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_GETPID);
    frame.rsp = 0x600001u; /* unmapped user stack page */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_GETPID);
    frame.rsp = 0x400001u; /* mapped but read-only code page */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_GETPID);
    frame.ss = 0x10u; /* kernel data selector is not a ring-3 stack */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_GETPID);
    frame.rip = 0x600000; /* unmapped user instruction pointer */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    /* Native window syscalls validate and copy all user-owned arguments. */
    memcpy(user_data_page, "Test App", 9u);
    editek_window_rect_t rect = {0u, 0u, 120u, 80u, 0x00112233u};
    memcpy(user_data_page + 64u, &rect, sizeof(rect));
    memcpy(user_data_page + 192u, "Hello", 6u);
    editek_window_text_t text_args = {
        8u, 8u, 0x00FFFFFFu, 0u,
        (const char *)(uintptr_t)0x4020C0u
    };
    memcpy(user_data_page + 128u, &text_args, sizeof(text_args));

    frame = valid_frame(EDITEK_SYS_WINDOW_CREATE);
    frame.rdi = 0x402000u;
    frame.rsi = 120u;
    frame.rdx = 80u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax > 0);
    int window_handle = (int)frame.rax;

    frame = valid_frame(EDITEK_SYS_WINDOW_FILL_RECT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x402040u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0);

    frame = valid_frame(EDITEK_SYS_WINDOW_DRAW_TEXT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x402080u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0);

    frame = valid_frame(EDITEK_SYS_WINDOW_PRESENT);
    frame.rdi = (uint64_t)window_handle;
    test_process.pid = 43u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    test_process.pid = 42u;
    frame = valid_frame(EDITEK_SYS_WINDOW_PRESENT);
    frame.rdi = (uint64_t)window_handle;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0);

    frame = valid_frame(EDITEK_SYS_WINDOW_FILL_RECT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x600000u; /* unmapped user rectangle */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    /* Key and close-request events are copied back to writable user memory. */
    assert(editek_window_post_key_event(0x1Eu, 0, EDITEK_KEY_MOD_SHIFT));
    frame = valid_frame(EDITEK_SYS_WINDOW_POLL_EVENT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x600000u; /* unmapped destination must not consume the event */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    frame = valid_frame(EDITEK_SYS_WINDOW_POLL_EVENT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x400000u; /* read-only code page is not a valid output */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

    frame = valid_frame(EDITEK_SYS_WINDOW_POLL_EVENT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x402100u;
    test_process.pid = 43u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    test_process.pid = 42u;
    frame = valid_frame(EDITEK_SYS_WINDOW_POLL_EVENT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x402100u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 1u);
    editek_window_event_t event;
    memcpy(&event, user_data_page + 256u, sizeof(event));
    assert(event.type == EDITEK_WINDOW_EVENT_KEY_DOWN);
    assert(event.code == 0x1Eu);
    assert(event.modifiers == EDITEK_KEY_MOD_SHIFT);

    assert(editek_window_post_key_event(0x1Eu, 1, 0));
    frame = valid_frame(EDITEK_SYS_WINDOW_POLL_EVENT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x402100u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 1u);
    memcpy(&event, user_data_page + 256u, sizeof(event));
    assert(event.type == EDITEK_WINDOW_EVENT_KEY_UP);
    assert(event.code == 0x1Eu);
    assert(event.modifiers == 0);

    assert(editek_window_post_mouse_event(190, 80, 1u, 1));
    frame = valid_frame(EDITEK_SYS_WINDOW_POLL_EVENT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x402100u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 1u);
    memcpy(&event, user_data_page + 256u, sizeof(event));
    assert(event.type == EDITEK_WINDOW_EVENT_CLOSE_REQUEST);

    frame = valid_frame(EDITEK_SYS_WINDOW_POLL_EVENT);
    frame.rdi = (uint64_t)window_handle;
    frame.rsi = 0x402100u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0u);

    frame = valid_frame(EDITEK_SYS_WINDOW_CLOSE);
    frame.rdi = (uint64_t)window_handle;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0);
    editek_window_snapshot_t snapshot;
    assert(!editek_window_get_snapshot(0, &snapshot));

    frame = valid_frame(99);
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -38);

    frame = valid_frame(EDITEK_SYS_GETPID);
    frame.cs = 0x08; /* ring 0 is not a user syscall context */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);
    assert(!editek_syscall_test_passed()); /* EXIT is tested by the boot self-test. */
    return 0;
}
