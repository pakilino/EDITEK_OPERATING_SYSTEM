#include "elf_loader.h"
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
    test_large_image_load();
    puts("EDITEK ELF LOADER TEST: PASS");
    return 0;
}
