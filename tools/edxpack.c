#include "executable_format.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define MAX_INPUT_SIZE (64u * 1024u * 1024u)
#define USER_MIN 0x10000ULL
#define USER_TOP 0x0000800000000000ULL

typedef struct __attribute__((packed)) {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} elf_header_t;

typedef struct __attribute__((packed)) {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
} elf_program_header_t;

typedef struct {
    const elf_program_header_t *program;
} source_segment_t;

_Static_assert(sizeof(elf_header_t) == 64u, "ELF64 header ABI");
_Static_assert(sizeof(elf_program_header_t) == 56u, "ELF64 program ABI");

static int range_ok(uint64_t offset, uint64_t length, size_t size) {
    return offset <= size && length <= (uint64_t)size - offset;
}

static int add_ok(uint64_t a, uint64_t b, uint64_t *out) {
    if (b > UINT64_MAX - a) return 0;
    *out = a + b;
    return 1;
}

static uint64_t checksum(const uint8_t *bytes, size_t size) {
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = sizeof(editek_executable_header_t); i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

static uint8_t *read_file(const char *path, size_t *size_out) {
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return 0; }
    long length = ftell(file);
    if (length <= 0 || (uint64_t)length > MAX_INPUT_SIZE ||
        fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return 0;
    }
    uint8_t *bytes = malloc((size_t)length);
    if (!bytes) { fclose(file); return 0; }
    if (fread(bytes, 1, (size_t)length, file) != (size_t)length) {
        free(bytes);
        fclose(file);
        return 0;
    }
    fclose(file);
    *size_out = (size_t)length;
    return bytes;
}

static int validate_elf(const uint8_t *bytes, size_t size,
                        const elf_header_t **header_out,
                        source_segment_t segments[EDI_EXECUTABLE_MAX_SEGMENTS],
                        uint32_t *count_out) {
    if (!bytes || size < sizeof(elf_header_t)) return 0;
    const elf_header_t *header = (const elf_header_t *)bytes;
    if (header->ident[0] != 0x7Fu || header->ident[1] != 'E' ||
        header->ident[2] != 'L' || header->ident[3] != 'F' ||
        header->ident[4] != 2u || header->ident[5] != 1u ||
        header->ident[6] != 1u || header->type != 2u ||
        header->machine != 62u || header->version != 1u ||
        header->ehsize != sizeof(*header) ||
        header->phentsize != sizeof(elf_program_header_t) ||
        !header->phnum || header->phnum > 64u ||
        !range_ok(header->phoff,
            (uint64_t)header->phnum * header->phentsize, size) ||
        header->entry < USER_MIN || header->entry >= USER_TOP) {
        fprintf(stderr, "ELF header is not a supported static x86-64 ET_EXEC image.\n");
        return 0;
    }

    const elf_program_header_t *programs =
        (const elf_program_header_t *)(bytes + header->phoff);
    uint32_t count = 0;
    int entry_executable = 0;
    for (uint16_t i = 0; i < header->phnum; ++i) {
        const elf_program_header_t *program = &programs[i];
        if (program->type == 1u)
            fprintf(stderr, "PT_LOAD %u: off=%llx vaddr=%llx filesz=%llx memsz=%llx flags=%x align=%llx\\n",
                    i, (unsigned long long)program->offset,
                    (unsigned long long)program->vaddr,
                    (unsigned long long)program->filesz,
                    (unsigned long long)program->memsz, program->flags,
                    (unsigned long long)program->align);
        if (program->type != 1u) {
            if (program->type == 2u || program->type == 3u ||
                program->type == 7u)
                return 0;
            continue;
        }
        uint64_t end = 0;
        if (count >= EDI_EXECUTABLE_MAX_SEGMENTS ||
            !program->memsz || program->filesz > program->memsz ||
            !range_ok(program->offset, program->filesz, size) ||
            (program->offset & (EDI_EXECUTABLE_PAGE_SIZE - 1u)) ||
            (program->vaddr & (EDI_EXECUTABLE_PAGE_SIZE - 1u)) ||
            program->align != EDI_EXECUTABLE_PAGE_SIZE ||
            (program->flags & ~7u) ||
            ((program->flags & 6u) == 6u) ||
            program->vaddr < USER_MIN || program->vaddr >= USER_TOP ||
            !add_ok(program->vaddr, program->memsz, &end) ||
            end > USER_TOP)
            return 0;

        uint64_t rounded = (end + EDI_EXECUTABLE_PAGE_SIZE - 1u) &
                           ~(uint64_t)(EDI_EXECUTABLE_PAGE_SIZE - 1u);
        if (rounded < end || rounded > USER_TOP) return 0;
        if ((program->flags & EDI_EXECUTABLE_FLAG_EXEC) &&
            header->entry >= program->vaddr && header->entry < end)
            entry_executable = 1;

        for (uint32_t j = 0; j < count; ++j) {
            const elf_program_header_t *previous = segments[j].program;
            uint64_t previous_end = previous->vaddr + previous->memsz;
            uint64_t previous_rounded =
                (previous_end + EDI_EXECUTABLE_PAGE_SIZE - 1u) &
                ~(uint64_t)(EDI_EXECUTABLE_PAGE_SIZE - 1u);
            if (program->vaddr < previous_rounded &&
                rounded > previous->vaddr)
                return 0;
        }
        segments[count++].program = program;
    }
    if (!count || !entry_executable) return 0;
    *header_out = header;
    *count_out = count;
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 3 || !strcmp(argv[1], "--help")) {
        fprintf(argc == 3 ? stdout : stderr,
            "Usage: %s INPUT.ELF OUTPUT.EDX\n", argv[0]);
        return argc == 3 ? 0 : 2;
    }

    size_t input_size = 0;
    uint8_t *input = read_file(argv[1], &input_size);
    if (!input) {
        fprintf(stderr, "Could not read ELF input (maximum 64 MiB).\n");
        return 1;
    }

    const elf_header_t *elf = 0;
    source_segment_t sources[EDI_EXECUTABLE_MAX_SEGMENTS] = {{0}};
    uint32_t segment_count = 0;
    if (!validate_elf(input, input_size, &elf, sources, &segment_count)) {
        fprintf(stderr, "Input is not a supported static EDITEK x86-64 ELF image.\n");
        free(input);
        return 1;
    }

    uint64_t table_end = sizeof(editek_executable_header_t) +
        (uint64_t)segment_count * sizeof(editek_executable_segment_t);
    uint64_t payload_offset = (table_end + 15u) & ~15ULL;
    uint64_t output_size = payload_offset;
    for (uint32_t i = 0; i < segment_count; ++i) {
        output_size = (output_size + 15u) & ~15ULL;
        if (sources[i].program->filesz > MAX_INPUT_SIZE - output_size) {
            free(input);
            fprintf(stderr, "Executable image exceeds the 64 MiB limit.\n");
            return 1;
        }
        output_size += sources[i].program->filesz;
    }
    if (output_size > MAX_INPUT_SIZE) {
        free(input);
        fprintf(stderr, "Executable image exceeds the 64 MiB limit.\n");
        return 1;
    }

    uint8_t *output = calloc(1, (size_t)output_size);
    if (!output) { free(input); return 1; }
    editek_executable_header_t *header =
        (editek_executable_header_t *)output;
    memcpy(header->magic, EDI_EXECUTABLE_MAGIC, 8);
    header->version = EDI_EXECUTABLE_VERSION;
    header->architecture = EDI_EXECUTABLE_ARCH_X86_64;
    header->header_size = sizeof(*header);
    header->segment_count = segment_count;
    header->entry = elf->entry;
    header->image_size = output_size;
    header->segment_table_offset = sizeof(*header);
    header->payload_offset = payload_offset;

    editek_executable_segment_t *destination_segments =
        (editek_executable_segment_t *)(output +
            header->segment_table_offset);
    uint64_t cursor = payload_offset;
    for (uint32_t i = 0; i < segment_count; ++i) {
        const elf_program_header_t *source = sources[i].program;
        cursor = (cursor + 15u) & ~15ULL;
        editek_executable_segment_t *destination =
            &destination_segments[i];
        destination->virtual_address = source->vaddr;
        destination->file_offset = cursor;
        destination->file_size = source->filesz;
        destination->memory_size = source->memsz;
        destination->flags = source->flags;
        destination->alignment = EDI_EXECUTABLE_PAGE_SIZE;
        if (source->filesz)
            memcpy(output + cursor, input + source->offset,
                   (size_t)source->filesz);
        cursor += source->filesz;
    }
    header->checksum = checksum(output, (size_t)output_size);

    FILE *file = fopen(argv[2], "wb");
    if (!file) {
        fprintf(stderr, "Could not create native executable output.\n");
        free(output); free(input); return 1;
    }
    size_t written = fwrite(output, 1, (size_t)output_size, file);
    int close_status = fclose(file);
    int success = written == output_size && close_status == 0;
    if (!success) fprintf(stderr, "Failed writing native executable.\n");
    else printf("Created native EDITEK executable %s (%llu bytes, %u segments).\n",
                argv[2], (unsigned long long)output_size, segment_count);
    free(output);
    free(input);
    return success ? 0 : 1;
}
