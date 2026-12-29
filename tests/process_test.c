#include "process.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PAGE_COUNT 256u

static uint8_t pages[PAGE_COUNT][4096];
static int used[PAGE_COUNT];
static int allocation_budget = -1;
static int fail_process_stack_translation;
static unsigned failure_test_allocations;
static uint64_t fail_translate_physical;

static uint64_t alloc_page(void *context) {
    (void)context;
    if (allocation_budget == 0) return 0;
    if (allocation_budget > 0) --allocation_budget;
    for (unsigned i = 1; i < PAGE_COUNT; ++i) {
        if (!used[i]) {
            used[i] = 1;
            memset(pages[i], 0, sizeof(pages[i]));
            uint64_t physical = (uint64_t)i * 4096u;
            if (fail_process_stack_translation &&
                ++failure_test_allocations == 2u)
                fail_translate_physical = physical;
            return physical;
        }
    }
    return 0;
}

static void free_page(void *context, uint64_t physical) {
    (void)context;
    unsigned index = (unsigned)(physical / 4096u);
    assert(index < PAGE_COUNT && used[index]);
    used[index] = 0;
}

static void *phys_to_virt(void *context, uint64_t physical) {
    (void)context;
    if (physical == fail_translate_physical) return NULL;
    unsigned index = (unsigned)(physical / 4096u);
    return index < PAGE_COUNT && used[index] ? pages[index] : NULL;
}

static void invalidate(void *context, uint64_t virtual_address) {
    (void)context;
    (void)virtual_address;
}

static int activate(void *context, uint64_t root) {
    (void)context;
    return root != 0;
}

static unsigned allocated_page_count(void) {
    unsigned count = 0;
    for (unsigned i = 0; i < PAGE_COUNT; ++i)
        if (used[i]) ++count;
    return count;
}

int main(void) {
    vmm_space_t kernel;
    uint64_t kernel_root = alloc_page(NULL);
    assert(kernel_root);
    assert(vmm_space_init(&kernel, kernel_root, 0, alloc_page, free_page,
                          phys_to_virt, invalidate));

    editek_as_manager_t spaces;
    assert(editek_as_manager_init(&spaces, &kernel, activate, NULL));

    editek_process_manager_t manager;
    assert(editek_process_manager_init(&manager, &spaces));

    /* Fail the kernel-stack allocation after the address-space root succeeds.
       The partially created address space must be destroyed without a leak. */
    unsigned pages_before_failed_create = allocated_page_count();
    allocation_budget = 1;
    assert(!editek_process_create(&manager, 0, "allocation-failure"));
    allocation_budget = -1;
    assert(editek_process_count(&manager) == 0);
    assert(allocated_page_count() == pages_before_failed_create);

    /* Fail translation of the process kernel stack after its address space
       has been created; both allocations must be released. */
    unsigned pages_before_failed_stack_map = allocated_page_count();
    failure_test_allocations = 0;
    fail_translate_physical = 0;
    fail_process_stack_translation = 1;
    assert(!editek_process_create(&manager, 0, "stack-map-failure"));
    fail_process_stack_translation = 0;
    fail_translate_physical = 0;
    assert(editek_process_count(&manager) == 0);
    assert(allocated_page_count() == pages_before_failed_stack_map);

    assert(!editek_process_create(NULL, 0, "invalid"));
    assert(!editek_process_create(&manager, 0, NULL));
    assert(!editek_process_create(&manager, 0, ""));

    editek_process_t *parent = editek_process_create(&manager, 0, "init");
    assert(parent && parent->pid == 1);
    assert(parent->state == EDI_PROCESS_CREATED);
    assert(parent->kernel_stack_virtual && parent->kernel_stack_physical);
    assert(parent->capabilities == 0 && parent->termination_requested == 0);
    assert(parent->user_heap_base == 0 && parent->user_heap_break == 0 &&
           parent->user_heap_limit == 0);
    assert(!editek_process_has_capability(parent, EDI_PROCESS_CAP_WINDOW));
    parent->capabilities = EDI_PROCESS_CAP_WINDOW | EDI_PROCESS_CAP_FILE_READ;
    assert(editek_process_has_capability(parent, EDI_PROCESS_CAP_WINDOW));
    assert(editek_process_has_capability(parent, EDI_PROCESS_CAP_FILE_READ));
    assert(!editek_process_has_capability(parent, EDI_PROCESS_CAP_FILE_WRITE));
    assert(!editek_process_has_capability(parent,
        EDI_PROCESS_CAP_FILE_READ | EDI_PROCESS_CAP_FILE_WRITE));
    assert(editek_process_count(&manager) == 1);
    assert(editek_process_find(&manager, parent->pid) == parent);
    assert(!editek_process_create(&manager, 999, "orphan"));

    editek_process_t *child =
        editek_process_create(&manager, parent->pid, "child-process");
    assert(child && child->parent_pid == parent->pid);
    assert(child->pid != parent->pid);
    assert(editek_process_count(&manager) == 2);

    assert(!editek_process_reap(&manager, child->pid));
    assert(editek_process_set_ready(parent));
    assert(editek_process_set_running(parent));
    assert(!editek_process_set_ready(parent));
    assert(editek_process_set_blocked(parent));
    assert(editek_process_set_ready(parent));
    assert(editek_process_set_running(parent));

    assert(editek_process_request_exit(child, -9));
    assert(child->termination_requested && child->exit_code == -9);
    assert(editek_process_exit(child, 23));
    assert(child->exit_code == 23);
    assert(!editek_process_request_exit(child, 0));
    assert(!editek_process_set_running(child));

    /* A process address space must never be destroyed while it is active. */
    assert(editek_as_activate(&child->address_space));
    unsigned pages_before_reap = allocated_page_count();
    assert(!editek_process_reap(&manager, child->pid));
    assert(allocated_page_count() == pages_before_reap);
    assert(editek_as_activate_kernel(&spaces));
    uint32_t child_pid = child->pid;
    assert(editek_process_reap(&manager, child_pid));
    assert(!editek_process_find(&manager, child_pid));
    assert(child->capabilities == 0 && child->termination_requested == 0);
    assert(child->user_heap_base == 0 && child->user_heap_break == 0 &&
           child->user_heap_limit == 0);
    assert(editek_process_count(&manager) == 1);

    assert(editek_process_exit(parent, 0));
    uint32_t parent_pid = parent->pid;
    assert(editek_process_reap(&manager, parent_pid));
    assert(!editek_process_find(&manager, parent_pid));
    assert(editek_process_count(&manager) == 0);
    assert(allocated_page_count() == 1); /* only the kernel root remains */

    /* The fixed process table must reject overflow and release every slot. */
    editek_process_t *processes[EDI_PROCESS_MAX];
    uint32_t pids[EDI_PROCESS_MAX];
    for (unsigned i = 0; i < EDI_PROCESS_MAX; ++i) {
        processes[i] = editek_process_create(&manager, 0, "capacity-test");
        assert(processes[i]);
        pids[i] = processes[i]->pid;
        assert(pids[i] != 0);
        for (unsigned j = 0; j < i; ++j) assert(pids[i] != pids[j]);
    }
    assert(editek_process_count(&manager) == EDI_PROCESS_MAX);
    assert(!editek_process_create(&manager, 0, "capacity-overflow"));
    for (unsigned i = 0; i < EDI_PROCESS_MAX; ++i) {
        assert(editek_process_exit(processes[i], (int32_t)i));
        assert(editek_process_reap(&manager, pids[i]));
    }
    assert(editek_process_count(&manager) == 0);
    assert(allocated_page_count() == 1);

    /* Process names are bounded and process IDs must never wrap. */
    char long_name[EDI_PROCESS_NAME_MAX + 8u];
    for (unsigned i = 0; i < sizeof(long_name) - 1u; ++i)
        long_name[i] = 'p';
    long_name[sizeof(long_name) - 1u] = 0;
    editek_process_t *bounded_name =
        editek_process_create(&manager, 0, long_name);
    assert(bounded_name && bounded_name->name[EDI_PROCESS_NAME_MAX] == 0);
    for (unsigned i = 0; i < EDI_PROCESS_NAME_MAX; ++i)
        assert(bounded_name->name[i] == 'p');
    assert(editek_process_exit(bounded_name, 0));
    assert(editek_process_reap(&manager, bounded_name->pid));

    manager.next_pid = UINT32_MAX;
    editek_process_t *last_pid =
        editek_process_create(&manager, 0, "last-pid");
    assert(last_pid && last_pid->pid == UINT32_MAX);
    assert(manager.next_pid == 0);
    assert(!editek_process_create(&manager, 0, "wrapped-pid"));
    assert(editek_process_exit(last_pid, 0));
    assert(editek_process_reap(&manager, UINT32_MAX));
    assert(editek_process_count(&manager) == 0);
    assert(allocated_page_count() == 1);

    puts("process manager tests passed");
    return 0;
}
