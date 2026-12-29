#include "elf_loader.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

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

int main(void) {
    test_valid_image();
    test_header_and_image_bounds();
    test_segment_permissions_and_sizes();
    test_virtual_address_and_entry_constraints();
    test_unsupported_program_headers();
    test_overlapping_and_excessive_segments();
    return 0;
}
