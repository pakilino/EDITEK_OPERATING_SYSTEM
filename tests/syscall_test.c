#include "syscall.h"
#include "address_space.h"
#include "paging.h"
#include "vfs.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

#define USER_TOP 0x0000800000000000ULL

static editek_process_t test_process;
static uint8_t user_code_page[4096];
static uint8_t user_next_page[4096];
static uint8_t user_stack_page[4096];
static char diagnostic_output[160];
static unsigned yield_count;

const uint8_t editek_user_test_start[] = {0x90};
const uint8_t editek_user_test_end[] = {0x90, 0x90};

static void *mock_phys_to_virt(void *context, uint64_t physical) {
    (void)context;
    if (physical == 0x400000) return user_code_page;
    if (physical == 0x401000) return user_next_page;
    if (physical == 0x700000) return user_stack_page;
    return NULL;
}

int editek_as_translate(const editek_address_space_t *space,
                        uint64_t virtual_address, uint64_t *physical_address,
                        uint64_t *flags) {
    if (!space || !space->initialized || !physical_address || !flags ||
        virtual_address >= USER_TOP ||
        (virtual_address >= 0x600000 && virtual_address < 0x601000))
        return 0;
    *physical_address = virtual_address;
    *flags = VMM_PAGE_USER | VMM_PAGE_WRITABLE;
    return 1;
}

int editek_as_map_owned(editek_address_space_t *space,
                        uint64_t virtual_address, uint64_t flags) {
    (void)space; (void)virtual_address; (void)flags;
    return 1;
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
    memset(diagnostic_output, 0, sizeof(diagnostic_output));
    yield_count = 0;

    editek_syscall_test_reset();
    editek_syscall_frame_t frame = valid_frame(EDITEK_SYS_GETPID);
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 42);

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

    /* File syscalls are confined to the current process's private data root. */
    memcpy(user_code_page + 0x100u, "note.txt", sizeof("note.txt"));
    memcpy(user_code_page + 0x200u, "OK", 2u);
    frame = valid_frame(EDITEK_SYS_FILE_WRITE);
    frame.rdi = 0x400100u;
    frame.rsi = 0x400200u;
    frame.rdx = 2u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 2u);

    frame = valid_frame(EDITEK_SYS_FILE_READ);
    frame.rdi = 0x400100u;
    frame.rsi = 0x400300u;
    frame.rdx = 16u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 2u);
    assert(user_code_page[0x300u] == 'O' &&
           user_code_page[0x301u] == 'K');

    frame = valid_frame(EDITEK_SYS_FILE_DELETE);
    frame.rdi = 0x400100u;
    editek_syscall_dispatch(&frame);
    assert(frame.rax == 0u);

    memcpy(user_code_page + 0x100u, "../other", sizeof("../other"));
    frame = valid_frame(EDITEK_SYS_FILE_WRITE);
    frame.rdi = 0x400100u;
    frame.rsi = 0x400200u;
    frame.rdx = 2u;
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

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

    frame = valid_frame(EDITEK_SYS_GETPID);
    frame.rip = 0x600000; /* unmapped user instruction pointer */
    editek_syscall_dispatch(&frame);
    assert((int64_t)frame.rax == -1);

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
