#include "elf_loader.h"
#include "executable_format.h"
#include "paging.h"
#include "address_space.h"
#include "process.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_PAGE_COUNT 1024u
#define TEST_PHYSICAL_BASE 0x100000ULL

typedef struct __attribute__((packed)) {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} eh_t;

typedef struct __attribute__((packed)) {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
} ph_t;

static uint8_t test_pages[TEST_PAGE_COUNT][4096];
static uint8_t test_used[TEST_PAGE_COUNT];

void *kmalloc(size_t size) { return malloc(size); }
void kfree(void *pointer) { free(pointer); }

static uint64_t allocate_page(void *context) {
    (void)context;
    for (size_t i = 0; i < TEST_PAGE_COUNT; ++i) {
        if (!test_used[i]) {
            test_used[i] = 1;
            memset(test_pages[i], 0, sizeof(test_pages[i]));
            return TEST_PHYSICAL_BASE + i * VMM_PAGE_SIZE;
        }
    }
    return 0;
}

static void free_page(void *context, uint64_t physical) {
    (void)context;
    assert(physical >= TEST_PHYSICAL_BASE);
    uint64_t offset = physical - TEST_PHYSICAL_BASE;
    assert((offset & (VMM_PAGE_SIZE - 1u)) == 0);
    size_t index = (size_t)(offset / VMM_PAGE_SIZE);
    assert(index < TEST_PAGE_COUNT && test_used[index]);
    test_used[index] = 0;
}

static void *physical_to_virtual(void *context, uint64_t physical) {
    (void)context;
    if (physical < TEST_PHYSICAL_BASE) return 0;
    uint64_t offset = physical - TEST_PHYSICAL_BASE;
    if ((offset & (VMM_PAGE_SIZE - 1u)) != 0) return 0;
    size_t index = (size_t)(offset / VMM_PAGE_SIZE);
    return index < TEST_PAGE_COUNT && test_used[index]
        ? test_pages[index] : 0;
}

static unsigned used_pages(void) {
    unsigned count = 0;
    for (size_t i = 0; i < TEST_PAGE_COUNT; ++i)
        if (test_used[i]) ++count;
    return count;
}

static void make_header(eh_t *header, ph_t *program, uint64_t memory_size) {
    memset(header, 0, sizeof(*header));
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
    header->phentsize = sizeof(*program);
    header->phnum = 1;

    memset(program, 0, sizeof(*program));
    program->type = 1;
    program->flags = 5; /* readable + executable, never writable */
    program->offset = 4096;
    program->vaddr = 0x400000;
    program->filesz = 16;
    program->memsz = memory_size;
    program->align = 4096;
}

static size_t make_native_executable(uint8_t *image, size_t capacity) {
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
        (editek_executable_segment_t *)(image +
            header->segment_table_offset);
    segments[0].virtual_address = 0x400000u;
    segments[0].file_offset = payload_offset;
    segments[0].file_size = 16u;
    segments[0].memory_size = VMM_PAGE_SIZE;
    segments[0].flags = EDI_EXECUTABLE_FLAG_READ |
                        EDI_EXECUTABLE_FLAG_EXEC;
    segments[0].alignment = EDI_EXECUTABLE_PAGE_SIZE;
    segments[1].virtual_address = 0x401000u;
    segments[1].file_offset = payload_offset + 16u;
    segments[1].file_size = 8u;
    segments[1].memory_size = VMM_PAGE_SIZE;
    segments[1].flags = EDI_EXECUTABLE_FLAG_READ |
                        EDI_EXECUTABLE_FLAG_WRITE;
    segments[1].alignment = EDI_EXECUTABLE_PAGE_SIZE;
    for (unsigned i = 0; i < 16; ++i)
        image[payload_offset + i] = (uint8_t)(0xB0u + i);
    for (unsigned i = 0; i < 8; ++i)
        image[payload_offset + 16u + i] = (uint8_t)(0xD0u + i);
    header->checksum = editek_executable_checksum(image, image_size);
    return image_size;
}

static void test_native_validation(void) {
    uint8_t image[256];
    size_t image_size = make_native_executable(image, sizeof(image));
    editek_elf_image_info_t info;
    assert(editek_executable_validate(image, image_size, &info));
    assert(info.entry == 0x400000u && info.segment_count == 2u);
    assert(info.segments[0].offset == 144u);
    assert(info.segments[0].file_size == 16u);

    editek_executable_header_t *header =
        (editek_executable_header_t *)image;
    editek_executable_segment_t *segment =
        (editek_executable_segment_t *)(image +
            header->segment_table_offset);
    header->version++;
    assert(!editek_executable_validate(image, image_size, &info));
    header->version = EDI_EXECUTABLE_VERSION;
    header->architecture = 3u;
    assert(!editek_executable_validate(image, image_size, &info));
    header->architecture = EDI_EXECUTABLE_ARCH_X86_64;
    segment->flags = 7u;
    header->checksum = editek_executable_checksum(image, image_size);
    assert(!editek_executable_validate(image, image_size, &info));
    segment->flags = EDI_EXECUTABLE_FLAG_READ | EDI_EXECUTABLE_FLAG_EXEC;
    segment->file_offset = 0u;
    header->checksum = editek_executable_checksum(image, image_size);
    assert(!editek_executable_validate(image, image_size, &info));
    segment->file_offset = header->payload_offset;
    segment->file_size = segment->memory_size + 1u;
    header->checksum = editek_executable_checksum(image, image_size);
    assert(!editek_executable_validate(image, image_size, &info));
    segment->file_size = 16u;
    header->entry = 0x500000u;
    header->checksum = editek_executable_checksum(image, image_size);
    assert(!editek_executable_validate(image, image_size, &info));
}

static void test_native_executable_load(void) {
    vmm_set_nx_enabled(1);
    memset(test_used, 0, sizeof(test_used));
    uint64_t kernel_root = allocate_page(0);
    assert(kernel_root);
    vmm_space_t kernel_space;
    assert(vmm_space_init(&kernel_space, kernel_root, 0, allocate_page,
                          free_page, physical_to_virtual, 0));
    editek_as_manager_t address_spaces;
    assert(editek_as_manager_init(&address_spaces, &kernel_space, 0, 0));
    editek_process_manager_t processes;
    assert(editek_process_manager_init(&processes, &address_spaces));
    editek_process_t *process =
        editek_process_create(&processes, 0, "native-edx-test");
    assert(process);

    uint8_t image[256];
    size_t image_size = make_native_executable(image, sizeof(image));
    editek_elf_loaded_image_t loaded;
    unsigned baseline = used_pages();
    assert(!editek_executable_load(process, image, image_size,
                                   0x4000u, &loaded));
    assert(used_pages() == baseline);
    assert(editek_executable_load(process, image, image_size,
                                  0x540000u, &loaded));
    assert(loaded.entry == 0x400000u && loaded.stack_top == 0x540000u);
    assert(loaded.segment_count == 2u);

    uint64_t physical = 0, flags = 0;
    assert(editek_as_translate(&process->address_space, 0x400000u,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) && !(flags & VMM_PAGE_WRITABLE) &&
           !(flags & VMM_PAGE_NO_EXEC));
    uint8_t *page = physical_to_virtual(
        0, physical & ~(VMM_PAGE_SIZE - 1u));
    assert(page);
    for (unsigned i = 0; i < 16; ++i)
        assert(page[i] == (uint8_t)(0xB0u + i));

    uint64_t data_physical = 0, data_flags = 0;
    assert(editek_as_translate(&process->address_space, 0x401000u,
                               &data_physical, &data_flags));
    assert((data_flags & VMM_PAGE_USER) &&
           (data_flags & VMM_PAGE_WRITABLE) &&
           (data_flags & VMM_PAGE_NO_EXEC));
    uint8_t *data_page = physical_to_virtual(
        0, data_physical & ~(VMM_PAGE_SIZE - 1u));
    assert(data_page);
    for (unsigned i = 0; i < 8; ++i)
        assert(data_page[i] == (uint8_t)(0xD0u + i));

    uint32_t pid = process->pid;
    assert(editek_process_exit(process, 0));
    assert(editek_process_reap(&processes, pid));
    assert(used_pages() == 1u);
}

static void test_validation(void) {
    uint8_t image[8192] = {0};
    eh_t *header = (eh_t *)image;
    ph_t *program = (ph_t *)(image + sizeof(*header));
    make_header(header, program, VMM_PAGE_SIZE);
    editek_elf_image_info_t info;
    assert(editek_elf_validate(image, sizeof(image), &info));
    assert(info.entry == 0x400000 && info.segment_count == 1);

    header->machine = 3;
    assert(!editek_elf_validate(image, sizeof(image), &info));
    header->machine = 62;
    program->flags = 7; /* W+X must be rejected */
    assert(!editek_elf_validate(image, sizeof(image), &info));
    program->flags = 5;
    program->filesz = 5000;
    assert(!editek_elf_validate(image, sizeof(image), &info));
    program->filesz = 16;
    program->vaddr = 0x0000800000000000ULL;
    assert(!editek_elf_validate(image, sizeof(image), &info));
}

static void test_large_image_load(void) {
    vmm_set_nx_enabled(1);
    memset(test_used, 0, sizeof(test_used));
    uint64_t kernel_root = allocate_page(0);
    assert(kernel_root);

    vmm_space_t kernel_space;
    assert(vmm_space_init(&kernel_space, kernel_root, 0, allocate_page,
                          free_page, physical_to_virtual, 0));
    editek_as_manager_t address_spaces;
    assert(editek_as_manager_init(&address_spaces, &kernel_space, 0, 0));
    editek_process_manager_t processes;
    assert(editek_process_manager_init(&processes, &address_spaces));

    editek_process_t *process =
        editek_process_create(&processes, 0, "large-elf-test");
    assert(process);

    const uint64_t segment_pages = 300u;
    const uint64_t segment_bytes = segment_pages * VMM_PAGE_SIZE;
    uint8_t *image = calloc(1, 4096u + 16u);
    assert(image);
    eh_t *header = (eh_t *)image;
    ph_t *program = (ph_t *)(image + sizeof(*header));
    make_header(header, program, segment_bytes);
    for (unsigned i = 0; i < 16; ++i)
        image[4096u + i] = (uint8_t)(0xA0u + i);

    editek_elf_loaded_image_t loaded;
    unsigned baseline_pages = used_pages();
    assert(!editek_elf_load(process, image, 4096u + 16u,
                            0x4000u, &loaded));
    assert(used_pages() == baseline_pages);
    assert(editek_elf_load(process, image, 4096u + 16u,
                           0x540000u, &loaded));
    assert(loaded.entry == 0x400000u);
    assert(loaded.stack_top == 0x540000u);
    assert(loaded.segment_count == 1);
    assert(process->user_heap_base > 0x400000u);
    assert(process->user_heap_break == process->user_heap_base);
    assert(process->user_heap_limit > process->user_heap_base);
    assert(process->user_heap_limit - process->user_heap_base <=
           64u * 1024u * 1024u);

    uint64_t physical = 0, flags = 0;
    assert(editek_as_translate(&process->address_space, 0x400000u,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) && !(flags & VMM_PAGE_WRITABLE) &&
           !(flags & VMM_PAGE_NO_EXEC));
    uint8_t *first_page = physical_to_virtual(
        0, physical & ~(VMM_PAGE_SIZE - 1u));
    assert(first_page);
    for (unsigned i = 0; i < 16; ++i)
        assert(first_page[i] == (uint8_t)(0xA0u + i));

    assert(editek_as_translate(&process->address_space,
                               0x400000u + (segment_pages - 1u) * VMM_PAGE_SIZE,
                               &physical, &flags));
    assert(flags & VMM_PAGE_USER);

    assert(editek_as_translate(&process->address_space, 0x53C000u,
                               &physical, &flags));
    assert((flags & VMM_PAGE_USER) && (flags & VMM_PAGE_WRITABLE) &&
           (flags & VMM_PAGE_NO_EXEC));

    free(image);
    uint32_t pid = process->pid;
    assert(editek_process_exit(process, 0));
    assert(editek_process_reap(&processes, pid));
    assert(process->user_heap_base == 0 && process->user_heap_break == 0 &&
           process->user_heap_limit == 0);
    assert(used_pages() == 1u); /* only the kernel root remains */
}

int main(void) {
    test_validation();
    test_native_validation();
    test_large_image_load();
    test_native_executable_load();
    puts("EDITEK ELF/NATIVE EXECUTABLE LOADER TEST: PASS");
    return 0;
}
