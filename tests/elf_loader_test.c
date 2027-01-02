#include "elf_loader.h"
#include "executable_format.h"
#include "paging.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

typedef struct __attribute__((packed)) {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} test_elf_header_t;

typedef struct __attribute__((packed)) {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
} test_elf_program_header_t;


#define TEST_PAGE_COUNT 256u
static uint8_t test_pages[TEST_PAGE_COUNT][VMM_PAGE_SIZE];
static uint8_t test_page_used[TEST_PAGE_COUNT];
static int allocations_before_failure = -1;
static uint64_t active_root;

static uint64_t test_alloc_page(void *context) {
    (void)context;
    if (allocations_before_failure == 0) return 0;
    if (allocations_before_failure > 0) --allocations_before_failure;
    for (size_t i = 1; i < TEST_PAGE_COUNT; ++i) {
        if (!test_page_used[i]) {
            test_page_used[i] = 1;
            memset(test_pages[i], 0xA5, VMM_PAGE_SIZE);
            return (uint64_t)i * VMM_PAGE_SIZE;
        }
    }
    return 0;
}

static void test_free_page(void *context, uint64_t physical) {
    (void)context;
    assert((physical & (VMM_PAGE_SIZE - 1u)) == 0);
    size_t index = (size_t)(physical / VMM_PAGE_SIZE);
    assert(index > 0 && index < TEST_PAGE_COUNT && test_page_used[index]);
    test_page_used[index] = 0;
}

static void *test_phys_to_virt(void *context, uint64_t physical) {
    (void)context;
    if (physical & (VMM_PAGE_SIZE - 1u)) return NULL;
    size_t index = (size_t)(physical / VMM_PAGE_SIZE);
    if (!index || index >= TEST_PAGE_COUNT || !test_page_used[index])
        return NULL;
    return test_pages[index];
}

static void test_invalidate(void *context, uint64_t address) {
    (void)context; (void)address;
}

static int test_activate(void *context, uint64_t root) {
    (void)context;
    active_root = root;
    return 1;
}

static vmm_space_t test_kernel_space;
static editek_as_manager_t test_as_manager;

static void reset_page_allocator(void) {
    memset(test_pages, 0, sizeof(test_pages));
    memset(test_page_used, 0, sizeof(test_page_used));
    allocations_before_failure = -1;
    active_root = 0;
    vmm_set_nx_enabled(1);
}

static void init_test_process(editek_process_t *process) {
    memset(process, 0, sizeof(*process));
    uint64_t kernel_root = test_alloc_page(NULL);
    assert(kernel_root);
    assert(vmm_space_init(&test_kernel_space, kernel_root, NULL,
                          test_alloc_page, test_free_page,
                          test_phys_to_virt, test_invalidate));
    assert(editek_as_manager_init(&test_as_manager, &test_kernel_space,
                                  test_activate, NULL));
    assert(editek_as_create(&test_as_manager, &process->address_space));
}

static void destroy_test_process(editek_process_t *process) {
    assert(editek_as_destroy(&process->address_space));
    test_free_page(NULL, test_kernel_space.root_physical);
}

static void make_valid_image(uint8_t *bytes, size_t size) {
    memset(bytes, 0, size);
    test_elf_header_t *header = (test_elf_header_t *)bytes;
    header->ident[0] = 0x7f;
    header->ident[1] = 'E';
    header->ident[2] = 'L';
    header->ident[3] = 'F';
    header->ident[4] = 2;
    header->ident[5] = 1;
    header->ident[6] = 1;
    header->type = 2;
    header->machine = 62;
    header->version = 1;
    header->entry = 0x400000;
    header->phoff = sizeof(*header);
    header->ehsize = sizeof(*header);
    header->phentsize = sizeof(test_elf_program_header_t);
    header->phnum = 1;

    test_elf_program_header_t *program =
        (test_elf_program_header_t *)(bytes + header->phoff);
    program->type = 1;
    program->flags = 5; /* readable + executable */
    program->offset = 4096;
    program->vaddr = 0x400000;
    program->filesz = 16;
    program->memsz = 4096;
    program->align = 4096;
}


typedef struct {
    unsigned alloc_calls, free_calls, exit_calls, reap_calls, create_calls;
    unsigned fail_alloc_at;
    int read_failure, short_read, load_failure, thread_failure, process_failure;
    int bad_loaded_metadata;
    uint8_t image[8192];
    size_t image_size;
    editek_process_t process;
    void (*captured_entry)(void *);
    void *captured_argument;
    uint32_t captured_process_id;
} fake_launch_context_t;

static void *fake_launch_allocate(void *context, size_t size) {
    fake_launch_context_t *fake = context;
    ++fake->alloc_calls;
    if (fake->fail_alloc_at && fake->alloc_calls == fake->fail_alloc_at)
        return NULL;
    return malloc(size);
}
static void fake_launch_deallocate(void *context, void *memory) {
    fake_launch_context_t *fake = context;
    ++fake->free_calls;
    free(memory);
}
static int fake_launch_read(void *context, int node_id, uint64_t offset,
                            void *buffer, size_t length, size_t *bytes_read) {
    fake_launch_context_t *fake = context;
    if (node_id != 7 || offset != 0 || fake->read_failure ||
        length != fake->image_size) return 0;
    size_t amount = fake->short_read && length ? length - 1u : length;
    memcpy(buffer, fake->image, amount);
    *bytes_read = amount;
    return 1;
}
static editek_process_t *fake_launch_create_process(void *context,
                                                     uint32_t parent_pid,
                                                     const char *name) {
    fake_launch_context_t *fake = context;
    assert(parent_pid == 1 && strcmp(name, "TEST APP") == 0);
    if (fake->process_failure) return NULL;
    memset(&fake->process, 0, sizeof(fake->process));
    fake->process.pid = 123;
    fake->process.state = EDI_PROCESS_CREATED;
    return &fake->process;
}
static int fake_launch_load_image(void *context, editek_process_t *process,
                                  const void *image, size_t size,
                                  uint64_t stack_top,
                                  editek_elf_loaded_image_t *loaded) {
    fake_launch_context_t *fake = context;
    if (process != &fake->process || fake->load_failure ||
        stack_top != 0x700000) return 0;
    editek_elf_image_info_t info;
    if (!editek_elf_validate(image, size, &info)) return 0;
    loaded->entry = info.entry;
    loaded->stack_top = stack_top;
    loaded->segment_count = info.segment_count;
    if (fake->bad_loaded_metadata == 1) loaded->entry = 0;
    if (fake->bad_loaded_metadata == 2) loaded->stack_top = 0;
    if (fake->bad_loaded_metadata == 3)
        loaded->segment_count = EDI_ELF_MAX_LOAD_SEGMENTS + 1u;
    return 1;
}
static int fake_launch_create_thread(void *context, uint32_t process_id,
                                     const char *name, void (*entry)(void *),
                                     void *argument) {
    fake_launch_context_t *fake = context;
    ++fake->create_calls;
    if (process_id != 123 || strcmp(name, "TEST THREAD") != 0 ||
        fake->thread_failure) return 0;
    fake->captured_process_id = process_id;
    fake->captured_entry = entry;
    fake->captured_argument = argument;
    return 1;
}
static int fake_launch_exit_process(void *context, editek_process_t *process,
                                    int32_t code) {
    fake_launch_context_t *fake = context;
    assert(process == &fake->process && code == -1);
    ++fake->exit_calls;
    process->state = EDI_PROCESS_EXITED;
    return 1;
}
static int fake_launch_reap_process(void *context, uint32_t process_id) {
    fake_launch_context_t *fake = context;
    assert(process_id == 123 && fake->process.state == EDI_PROCESS_EXITED);
    ++fake->reap_calls;
    fake->process.pid = 0;
    fake->process.state = EDI_PROCESS_UNUSED;
    return 1;
}
static void fake_user_thread_entry(void *argument) { (void)argument; }

static void setup_launch_ops(fake_launch_context_t *fake,
                             editek_app_launch_ops_t *ops,
                             editek_app_launch_config_t *config) {
    memset(fake, 0, sizeof(*fake));
    memset(ops, 0, sizeof(*ops));
    ops->context = fake;
    ops->allocate = fake_launch_allocate;
    ops->deallocate = fake_launch_deallocate;
    ops->read_file = fake_launch_read;
    ops->create_process = fake_launch_create_process;
    ops->load_image = fake_launch_load_image;
    ops->create_thread = fake_launch_create_thread;
    ops->exit_process = fake_launch_exit_process;
    ops->reap_process = fake_launch_reap_process;
    config->parent_pid = 1;
    config->max_image_size = 64u * 1024u * 1024u;
    config->stack_top = 0x700000;
    config->process_name = "TEST APP";
    config->thread_name = "TEST THREAD";
    config->thread_entry = fake_user_thread_entry;
}

static void test_valid_image(void) {
    uint8_t bytes[8192];
    editek_elf_image_info_t info;
    make_valid_image(bytes, sizeof(bytes));
    assert(editek_elf_validate(bytes, sizeof(bytes), &info));
    assert(info.entry == 0x400000);
    assert(info.segment_count == 1);
    assert(info.segments[0].virtual_address == 0x400000);
    assert(info.segments[0].file_size == 16);
    assert(info.segments[0].memory_size == 4096);
}

static void test_header_and_image_bounds(void) {
    uint8_t bytes[8192];
    editek_elf_image_info_t info;
    make_valid_image(bytes, sizeof(bytes));
    assert(!editek_elf_validate(NULL, sizeof(bytes), &info));
    assert(!editek_elf_validate(bytes, sizeof(test_elf_header_t) - 1, &info));
    assert(!editek_elf_validate(bytes, 64u * 1024u * 1024u + 1u, &info));

    test_elf_header_t *header = (test_elf_header_t *)bytes;
    header->machine = 3;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    header->machine = 62;
    header->ident[4] = 1;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    header->ident[4] = 2;
    header->phoff = UINT64_MAX;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
}

static void test_segment_permissions_and_sizes(void) {
    uint8_t bytes[8192];
    editek_elf_image_info_t info;
    make_valid_image(bytes, sizeof(bytes));
    test_elf_program_header_t *program =
        (test_elf_program_header_t *)(bytes + sizeof(test_elf_header_t));

    test_elf_header_t *header = (test_elf_header_t *)bytes;
    test_elf_program_header_t *data =
        (test_elf_program_header_t *)(bytes + sizeof(*header) +
                                      sizeof(*program));
    header->phnum = 2;
    memset(data, 0, sizeof(*data));
    data->type = 1;
    data->flags = 6; /* readable + writable data is valid */
    data->offset = 0;
    data->vaddr = 0x401000;
    data->filesz = 0;
    data->memsz = 4096;
    data->align = 4096;
    assert(editek_elf_validate(bytes, sizeof(bytes), &info));
    header->phnum = 1;
    program->flags = 7; /* writable + executable is rejected */
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    program->flags = 5;
    program->filesz = 5000;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    program->filesz = 16;
    program->offset = 8192;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    program->offset = 4096;
    program->align = 8192;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
}

static void test_virtual_address_and_entry_constraints(void) {
    uint8_t bytes[8192];
    editek_elf_image_info_t info;
    make_valid_image(bytes, sizeof(bytes));
    test_elf_header_t *header = (test_elf_header_t *)bytes;
    test_elf_program_header_t *program =
        (test_elf_program_header_t *)(bytes + sizeof(*header));

    program->vaddr = 0x800000000000ULL;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    program->vaddr = 0x400001;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    program->vaddr = 0x400000;
    header->entry = 0x500000;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    header->entry = 0x400000;
    program->flags = 4; /* entry point is not in an executable segment */
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
}

static void test_unsupported_program_headers(void) {
    uint8_t bytes[8192];
    editek_elf_image_info_t info;
    make_valid_image(bytes, sizeof(bytes));
    test_elf_header_t *header = (test_elf_header_t *)bytes;
    test_elf_program_header_t *program =
        (test_elf_program_header_t *)(bytes + sizeof(*header));

    program->type = 3; /* PT_INTERP requires a dynamic linker */
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    program->type = 1;
    header->phnum = 0;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
    header->phnum = 65;
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
}

static void test_overlapping_and_excessive_segments(void) {
    uint8_t bytes[8192];
    editek_elf_image_info_t info;
    make_valid_image(bytes, sizeof(bytes));
    test_elf_header_t *header = (test_elf_header_t *)bytes;
    test_elf_program_header_t *program =
        (test_elf_program_header_t *)(bytes + sizeof(*header));

    header->phnum = 2;
    program[1] = program[0];
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));

    header->phnum = EDI_ELF_MAX_LOAD_SEGMENTS + 1u;
    for (uint32_t i = 0; i < header->phnum; ++i) {
        program[i] = program[0];
        program[i].vaddr = 0x400000u + (uint64_t)i * 4096u;
        program[i].flags = i == 0 ? 5u : 4u;
    }
    assert(!editek_elf_validate(bytes, sizeof(bytes), &info));
}


static void test_load_zeroes_segments_and_stack(void) {
    uint8_t bytes[8192];
    editek_process_t process;
    editek_elf_loaded_image_t loaded;
    make_valid_image(bytes, sizeof(bytes));
    reset_page_allocator();
    init_test_process(&process);
    assert(editek_elf_load(&process, bytes, sizeof(bytes), 0x700000, &loaded));
    assert(loaded.entry == 0x400000);
    assert(loaded.stack_top == 0x700000);
    assert(loaded.segment_count == 1);
    assert(process.user_heap_base > 0x400000u);
    assert(process.user_heap_break == process.user_heap_base);
    assert(process.user_heap_limit > process.user_heap_base);
    assert(process.user_heap_limit - process.user_heap_base <=
           64u * 1024u * 1024u);

    uint64_t physical = 0, flags = 0;
    assert(editek_as_translate(&process.address_space, 0x400000,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) != 0);
    assert((flags & VMM_PAGE_WRITABLE) == 0);
    uint8_t *segment_page = test_phys_to_virt(NULL,
        physical & ~(uint64_t)(VMM_PAGE_SIZE - 1u));
    assert(segment_page);
    assert(memcmp(segment_page, bytes + 4096, 16) == 0);
    for (size_t i = 16; i < VMM_PAGE_SIZE; ++i)
        assert(segment_page[i] == 0);

    uint64_t stack_base = loaded.stack_top -
        EDI_ELF_STACK_PAGES * VMM_PAGE_SIZE;
    assert(editek_as_translate(&process.address_space, stack_base,
                               &physical, &flags));
    assert((flags & (VMM_PAGE_USER | VMM_PAGE_WRITABLE | VMM_PAGE_NO_EXEC)) ==
           (VMM_PAGE_USER | VMM_PAGE_WRITABLE | VMM_PAGE_NO_EXEC));
    uint8_t *stack_page = test_phys_to_virt(NULL,
        physical & ~(uint64_t)(VMM_PAGE_SIZE - 1u));
    assert(stack_page);
    for (size_t i = 0; i < VMM_PAGE_SIZE; ++i)
        assert(stack_page[i] == 0);
    destroy_test_process(&process);
}

static void test_load_failure_rolls_back_user_mappings(void) {
    uint8_t bytes[8192];
    editek_process_t process;
    editek_elf_loaded_image_t loaded;
    uint64_t physical = 0, flags = 0;
    make_valid_image(bytes, sizeof(bytes));
    reset_page_allocator();
    init_test_process(&process);
    /* Segment mapping succeeds; stack mapping fails part-way through. */
    allocations_before_failure = 5;
    assert(!editek_elf_load(&process, bytes, sizeof(bytes), 0x700000, &loaded));
    allocations_before_failure = -1;
    assert(!editek_as_translate(&process.address_space, 0x400000,
                                &physical, &flags));
    assert(!editek_as_translate(&process.address_space, 0x6fc000,
                                &physical, &flags));
    destroy_test_process(&process);
}

static void test_load_rejects_stack_overlap_without_mapping(void) {
    uint8_t bytes[8192];
    editek_process_t process;
    editek_elf_loaded_image_t loaded;
    uint64_t physical = 0, flags = 0;
    make_valid_image(bytes, sizeof(bytes));
    reset_page_allocator();
    init_test_process(&process);
    assert(!editek_elf_load(&process, bytes, sizeof(bytes), 0x404000, &loaded));
    assert(!editek_as_translate(&process.address_space, 0x400000,
                                &physical, &flags));
    destroy_test_process(&process);
}


static void test_app_launch_success_and_context_transfer(void) {
    fake_launch_context_t fake;
    editek_app_launch_ops_t ops;
    editek_app_launch_config_t config={0};
    uint32_t pid=0;
    setup_launch_ops(&fake,&ops,&config);
    make_valid_image(fake.image,sizeof(fake.image));
    fake.image_size=sizeof(fake.image);
    assert(editek_app_launch(&ops,&config,7,fake.image_size,&pid));
    assert(pid==123);
    assert(fake.alloc_calls==2 && fake.free_calls==1);
    assert(fake.create_calls==1 && fake.exit_calls==0 && fake.reap_calls==0);
    assert(fake.captured_process_id==123);
    assert(fake.captured_entry==fake_user_thread_entry);
    editek_app_thread_context_t *thread_context=fake.captured_argument;
    assert(thread_context && thread_context->entry==0x400000);
    assert(thread_context->stack_top==0x700000);
    fake_launch_deallocate(&fake,thread_context);
    assert(fake.free_calls==2);
}

static void test_app_launch_read_and_process_failures(void) {
    fake_launch_context_t fake;
    editek_app_launch_ops_t ops;
    editek_app_launch_config_t config={0};
    uint32_t pid=99;

    setup_launch_ops(&fake,&ops,&config);
    make_valid_image(fake.image,sizeof(fake.image));
    fake.image_size=sizeof(fake.image);
    fake.read_failure=1;
    assert(!editek_app_launch(&ops,&config,7,fake.image_size,&pid));
    assert(pid==0 && fake.free_calls==1 && fake.exit_calls==0);

    setup_launch_ops(&fake,&ops,&config);
    make_valid_image(fake.image,sizeof(fake.image));
    fake.image_size=sizeof(fake.image);
    fake.short_read=1;
    assert(!editek_app_launch(&ops,&config,7,fake.image_size,&pid));
    assert(fake.free_calls==1 && fake.create_calls==0);

    setup_launch_ops(&fake,&ops,&config);
    make_valid_image(fake.image,sizeof(fake.image));
    fake.image_size=sizeof(fake.image);
    fake.process_failure=1;
    assert(!editek_app_launch(&ops,&config,7,fake.image_size,&pid));
    assert(fake.free_calls==1 && fake.exit_calls==0 && fake.reap_calls==0);
}

static void test_app_launch_rolls_back_load_and_thread_failures(void) {
    fake_launch_context_t fake;
    editek_app_launch_ops_t ops;
    editek_app_launch_config_t config={0};
    uint32_t pid=99;

    setup_launch_ops(&fake,&ops,&config);
    make_valid_image(fake.image,sizeof(fake.image));
    fake.image_size=sizeof(fake.image);
    fake.load_failure=1;
    assert(!editek_app_launch(&ops,&config,7,fake.image_size,&pid));
    assert(fake.free_calls==1 && fake.exit_calls==1 && fake.reap_calls==1);

    setup_launch_ops(&fake,&ops,&config);
    make_valid_image(fake.image,sizeof(fake.image));
    fake.image_size=sizeof(fake.image);
    fake.fail_alloc_at=2; /* executable image succeeds; thread context fails */
    assert(!editek_app_launch(&ops,&config,7,fake.image_size,&pid));
    assert(fake.free_calls==1 && fake.exit_calls==1 && fake.reap_calls==1);

    setup_launch_ops(&fake,&ops,&config);
    make_valid_image(fake.image,sizeof(fake.image));
    fake.image_size=sizeof(fake.image);
    fake.thread_failure=1;
    assert(!editek_app_launch(&ops,&config,7,fake.image_size,&pid));
    assert(fake.free_calls==2 && fake.exit_calls==1 && fake.reap_calls==1);
}


static void test_app_launch_rejects_incomplete_loaded_metadata(void) {
    for (int bad = 1; bad <= 3; ++bad) {
        fake_launch_context_t fake;
        editek_app_launch_ops_t ops;
        editek_app_launch_config_t config={0};
        uint32_t pid=99;
        setup_launch_ops(&fake,&ops,&config);
        make_valid_image(fake.image,sizeof(fake.image));
        fake.image_size=sizeof(fake.image);
        fake.bad_loaded_metadata=bad;
        assert(!editek_app_launch(&ops,&config,7,fake.image_size,&pid));
        assert(pid==0);
        assert(fake.free_calls==1);
        assert(fake.create_calls==0);
        assert(fake.exit_calls==1 && fake.reap_calls==1);
    }
}

static void test_app_launch_rejects_bad_sizes_before_allocation(void) {
    fake_launch_context_t fake;
    editek_app_launch_ops_t ops;
    editek_app_launch_config_t config={0};
    uint32_t pid=99;
    setup_launch_ops(&fake,&ops,&config);
    assert(!editek_app_launch(&ops,&config,7,32,&pid));
    assert(pid==0 && fake.alloc_calls==0);
    assert(!editek_app_launch(&ops,&config,7,64u*1024u*1024u+1u,&pid));
    assert(fake.alloc_calls==0);
}


static size_t make_native_test_image(uint8_t *image, size_t capacity) {
    const size_t payload_offset =
        (sizeof(editek_executable_header_t) +
         2u * sizeof(editek_executable_segment_t) + 15u) & ~15u;
    const size_t image_size = payload_offset + 24u;
    assert(capacity >= image_size);
    memset(image, 0, image_size);
    editek_executable_header_t *header =
        (editek_executable_header_t *)image;
    memcpy(header->magic, EDI_EXECUTABLE_MAGIC, 8);
    header->version = EDI_EXECUTABLE_VERSION;
    header->architecture = EDI_EXECUTABLE_ARCH_X86_64;
    header->header_size = sizeof(*header);
    header->segment_count = 2u;
    header->entry = 0x400000u;
    header->image_size = image_size;
    header->segment_table_offset = sizeof(*header);
    header->payload_offset = payload_offset;
    editek_executable_segment_t *segments =
        (editek_executable_segment_t *)(image + header->segment_table_offset);
    segments[0].virtual_address = 0x400000u;
    segments[0].file_offset = payload_offset;
    segments[0].file_size = 16u;
    segments[0].memory_size = VMM_PAGE_SIZE;
    segments[0].flags = EDI_EXECUTABLE_FLAG_READ | EDI_EXECUTABLE_FLAG_EXEC;
    segments[0].alignment = EDI_EXECUTABLE_PAGE_SIZE;
    segments[1].virtual_address = 0x401000u;
    segments[1].file_offset = payload_offset + 16u;
    segments[1].file_size = 8u;
    segments[1].memory_size = VMM_PAGE_SIZE;
    segments[1].flags = EDI_EXECUTABLE_FLAG_READ | EDI_EXECUTABLE_FLAG_WRITE;
    segments[1].alignment = EDI_EXECUTABLE_PAGE_SIZE;
    for (unsigned i = 0; i < 16u; ++i)
        image[payload_offset + i] = (uint8_t)(0xB0u + i);
    for (unsigned i = 0; i < 8u; ++i)
        image[payload_offset + 16u + i] = (uint8_t)(0xD0u + i);
    header->checksum = editek_executable_checksum(image, image_size);
    return image_size;
}

static void test_native_executable_validation(void) {
    uint8_t image[256];
    size_t size = make_native_test_image(image, sizeof(image));
    editek_elf_image_info_t info;
    assert(editek_executable_validate(image, size, &info));
    assert(info.entry == 0x400000u && info.segment_count == 2u);
    assert(info.segments[0].offset == 144u);
    assert(info.segments[0].file_size == 16u);
    assert(info.segments[1].flags == 6u);

    /* A correct header cannot make truncated or altered payload bytes valid. */
    image[size - 1u] ^= 0x5Au;
    assert(!editek_executable_validate(image, size, &info));
    image[size - 1u] ^= 0x5Au;
    assert(!editek_executable_validate(image, size - 1u, &info));

    editek_executable_header_t *header = (editek_executable_header_t *)image;
    editek_executable_segment_t *segment =
        (editek_executable_segment_t *)(image + header->segment_table_offset);
    header->version++;
    assert(!editek_executable_validate(image, size, &info));
    header->version = EDI_EXECUTABLE_VERSION;
    header->architecture = 3u;
    assert(!editek_executable_validate(image, size, &info));
    header->architecture = EDI_EXECUTABLE_ARCH_X86_64;
    header->segment_count = EDI_EXECUTABLE_MAX_SEGMENTS + 1u;
    header->checksum = editek_executable_checksum(image, size);
    assert(!editek_executable_validate(image, size, &info));
    header->segment_count = 2u;
    header->checksum = editek_executable_checksum(image, size);
    segment->flags = 7u;
    header->checksum = editek_executable_checksum(image, size);
    assert(!editek_executable_validate(image, size, &info));
    segment->flags = 5u;
    segment->file_offset = 0u;
    header->checksum = editek_executable_checksum(image, size);
    assert(!editek_executable_validate(image, size, &info));
    segment->file_offset = header->payload_offset;
    segment->file_size = segment->memory_size + 1u;
    header->checksum = editek_executable_checksum(image, size);
    assert(!editek_executable_validate(image, size, &info));
    segment->file_size = 16u;
    header->entry = 0x500000u;
    header->checksum = editek_executable_checksum(image, size);
    assert(!editek_executable_validate(image, size, &info));
}

static void test_native_executable_load(void) {
    reset_page_allocator();
    editek_process_t process;
    init_test_process(&process);
    uint8_t image[256];
    size_t size = make_native_test_image(image, sizeof(image));
    editek_elf_loaded_image_t loaded;
    unsigned baseline = 0;
    for (size_t i = 0; i < TEST_PAGE_COUNT; ++i)
        if (test_page_used[i]) ++baseline;

    assert(!editek_executable_load(&process, image, size, 0x4000u, &loaded));
    unsigned after_reject = 0;
    for (size_t i = 0; i < TEST_PAGE_COUNT; ++i)
        if (test_page_used[i]) ++after_reject;
    assert(after_reject == baseline);

    assert(editek_executable_load(&process, image, size, 0x540000u, &loaded));
    assert(loaded.entry == 0x400000u && loaded.stack_top == 0x540000u);
    assert(loaded.segment_count == 2u);

    uint64_t physical = 0, flags = 0;
    assert(editek_as_translate(&process.address_space, 0x400000u,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) && !(flags & VMM_PAGE_WRITABLE) &&
           !(flags & VMM_PAGE_NO_EXEC));
    uint8_t *rx = test_phys_to_virt(NULL, physical & ~(VMM_PAGE_SIZE - 1u));
    assert(rx);
    for (unsigned i = 0; i < 16u; ++i)
        assert(rx[i] == (uint8_t)(0xB0u + i));
    for (size_t i = 16u; i < VMM_PAGE_SIZE; ++i) assert(rx[i] == 0);

    assert(editek_as_translate(&process.address_space, 0x401000u,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) && (flags & VMM_PAGE_WRITABLE) &&
           (flags & VMM_PAGE_NO_EXEC));
    uint8_t *rw = test_phys_to_virt(NULL, physical & ~(VMM_PAGE_SIZE - 1u));
    assert(rw);
    for (unsigned i = 0; i < 8u; ++i)
        assert(rw[i] == (uint8_t)(0xD0u + i));
    for (size_t i = 8u; i < VMM_PAGE_SIZE; ++i) assert(rw[i] == 0);

    assert(editek_as_translate(&process.address_space, 0x53C000u,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) && (flags & VMM_PAGE_WRITABLE) &&
           (flags & VMM_PAGE_NO_EXEC));
    uint8_t *stack = test_phys_to_virt(NULL, physical & ~(VMM_PAGE_SIZE - 1u));
    assert(stack);
    for (size_t i = 0; i < VMM_PAGE_SIZE; ++i) assert(stack[i] == 0);
    destroy_test_process(&process);
}

int main(void) {
    test_valid_image();
    test_header_and_image_bounds();
    test_segment_permissions_and_sizes();
    test_virtual_address_and_entry_constraints();
    test_unsupported_program_headers();
    test_overlapping_and_excessive_segments();
    test_load_zeroes_segments_and_stack();
    test_load_failure_rolls_back_user_mappings();
    test_load_rejects_stack_overlap_without_mapping();
    test_app_launch_success_and_context_transfer();
    test_app_launch_read_and_process_failures();
    test_app_launch_rolls_back_load_and_thread_failures();
    test_app_launch_rejects_incomplete_loaded_metadata();
    test_app_launch_rejects_bad_sizes_before_allocation();
    test_native_executable_validation();
    test_native_executable_load();
    return 0;
}
