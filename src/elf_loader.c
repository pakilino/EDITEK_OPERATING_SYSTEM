#include "elf_loader.h"
#include "executable_format.h"
#include "paging.h"
#include "heap.h"
#include <stddef.h>
#include <stdint.h>

#define USER_MIN 0x10000ULL
#define USER_TOP 0x0000800000000000ULL
#define PAGE_MASK (VMM_PAGE_SIZE - 1u)
#define MAX_IMAGE (64u * 1024u * 1024u)
#define MAX_MAPPED_PAGES (MAX_IMAGE / VMM_PAGE_SIZE + EDI_ELF_STACK_PAGES)

static int zero_user_page(editek_process_t *process, uint64_t address) {
    uint64_t physical = 0, flags = 0;
    if (!editek_as_translate(&process->address_space, address, &physical, &flags) ||
        !(flags & VMM_PAGE_USER)) return 0;
    uint8_t *page = (uint8_t *)process->address_space.vmm.phys_to_virt(
        process->address_space.vmm.context, physical & ~PAGE_MASK);
    if (!page) return 0;
    for (size_t i = 0; i < VMM_PAGE_SIZE; ++i) page[i] = 0;
    return 1;
}


typedef struct __attribute__((packed)) {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} ehdr_t;

typedef struct __attribute__((packed)) {
    uint32_t type, flags;
    uint64_t offset, vaddr, paddr, filesz, memsz, align;
} phdr_t;

static int range_ok(uint64_t offset, uint64_t length, size_t size) {
    return offset <= size && length <= (uint64_t)size - offset;
}

static int add_ok(uint64_t a, uint64_t b, uint64_t *out) {
    if (b > UINT64_MAX - a) return 0;
    *out = a + b;
    return 1;
}

int editek_elf_validate(const void *image, size_t size,
                        editek_elf_image_info_t *out) {
    if (!image || !out || size < sizeof(ehdr_t) || size > MAX_IMAGE)
        return 0;

    const uint8_t *bytes = image;
    const ehdr_t *header = (const ehdr_t *)bytes;
    if (header->ident[0] != 0x7f || header->ident[1] != 'E' ||
        header->ident[2] != 'L' || header->ident[3] != 'F' ||
        header->ident[4] != 2 || header->ident[5] != 1 ||
        header->ident[6] != 1 || header->type != 2 ||
        header->machine != 62 || header->version != 1 ||
        header->ehsize != sizeof(*header) ||
        header->phentsize != sizeof(phdr_t) || !header->phnum ||
        header->phnum > 64 ||
        !range_ok(header->phoff,
                  (uint64_t)header->phnum * header->phentsize, size))
        return 0;

    out->entry = header->entry;
    out->segment_count = 0;
    int entry_is_executable = 0;
    const phdr_t *programs = (const phdr_t *)(bytes + header->phoff);

    for (uint16_t i = 0; i < header->phnum; ++i) {
        const phdr_t *program = &programs[i];
        if (program->type != 1) {
            if (program->type == 2 || program->type == 3 ||
                program->type == 7)
                return 0;
            continue;
        }

        if (out->segment_count >= EDI_ELF_MAX_LOAD_SEGMENTS ||
            !program->memsz || program->filesz > program->memsz ||
            !range_ok(program->offset, program->filesz, size) ||
            (program->offset & PAGE_MASK) ||
            (program->vaddr & PAGE_MASK) ||
            (program->align && program->align != VMM_PAGE_SIZE) ||
            (program->flags & ~7u) ||
            ((program->flags & 3u) == 3u))
            return 0;

        uint64_t end = 0;
        if (program->vaddr < USER_MIN || program->vaddr >= USER_TOP ||
            !add_ok(program->vaddr, program->memsz, &end) ||
            end > USER_TOP)
            return 0;

        uint64_t rounded = (end + PAGE_MASK) & ~PAGE_MASK;
        if (rounded < end || rounded > USER_TOP) return 0;

        if ((program->flags & 1u) &&
            header->entry >= program->vaddr && header->entry < end)
            entry_is_executable = 1;

        for (uint32_t j = 0; j < out->segment_count; ++j) {
            const editek_elf_segment_t *previous = &out->segments[j];
            uint64_t previous_end =
                previous->virtual_address + previous->memory_size;
            uint64_t previous_rounded =
                (previous_end + PAGE_MASK) & ~PAGE_MASK;
            if (program->vaddr < previous_rounded &&
                rounded > previous->virtual_address)
                return 0;
        }

        editek_elf_segment_t *segment =
            &out->segments[out->segment_count++];
        segment->offset = program->offset;
        segment->virtual_address = program->vaddr;
        segment->file_size = program->filesz;
        segment->memory_size = program->memsz;
        segment->flags = program->flags;
    }

    return out->segment_count && entry_is_executable;
}

uint64_t editek_executable_checksum(const void *image, size_t size) {
    if (!image || size < sizeof(editek_executable_header_t)) return 0;
    const uint8_t *bytes = image;
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = sizeof(editek_executable_header_t); i < size; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

int editek_executable_validate(const void *image, size_t size,
                               editek_elf_image_info_t *out) {
    if (!image || !out || size < sizeof(editek_executable_header_t) ||
        size > MAX_IMAGE)
        return 0;
    const uint8_t *bytes = image;
    const editek_executable_header_t *header =
        (const editek_executable_header_t *)bytes;
    if (header->magic[0] != 'E' || header->magic[1] != 'D' ||
        header->magic[2] != 'I' || header->magic[3] != 'T' ||
        header->magic[4] != 'E' || header->magic[5] != 'K' ||
        header->magic[6] != 'X' || header->magic[7] != '1')
        return editek_elf_validate(image, size, out);

    if (header->version != EDI_EXECUTABLE_VERSION ||
        header->architecture != EDI_EXECUTABLE_ARCH_X86_64 ||
        header->header_size != sizeof(*header) ||
        header->image_size != size ||
        header->segment_count == 0 ||
        header->segment_count > EDI_EXECUTABLE_MAX_SEGMENTS ||
        header->segment_table_offset != sizeof(*header) ||
        (header->payload_offset & 15u) ||
        header->payload_offset > size ||
        !range_ok(header->segment_table_offset,
                  (uint64_t)header->segment_count *
                    sizeof(editek_executable_segment_t), size) ||
        header->segment_table_offset +
            (uint64_t)header->segment_count *
                sizeof(editek_executable_segment_t) > header->payload_offset ||
        header->checksum != editek_executable_checksum(image, size) ||
        header->entry < USER_MIN || header->entry >= USER_TOP)
        return 0;

    const editek_executable_segment_t *segments =
        (const editek_executable_segment_t *)(bytes +
            header->segment_table_offset);
    out->entry = header->entry;
    out->segment_count = 0;
    int entry_is_executable = 0;

    for (uint32_t i = 0; i < header->segment_count; ++i) {
        const editek_executable_segment_t *source = &segments[i];
        uint64_t end = 0;
        if (!source->memory_size ||
            source->file_size > source->memory_size ||
            source->file_offset < header->payload_offset ||
            !range_ok(source->file_offset, source->file_size, size) ||
            (source->virtual_address & PAGE_MASK) ||
            source->virtual_address < USER_MIN ||
            source->virtual_address >= USER_TOP ||
            !add_ok(source->virtual_address, source->memory_size, &end) ||
            end > USER_TOP ||
            (source->flags & ~7u) ||
            ((source->flags & 3u) == 3u) ||
            source->alignment != EDI_EXECUTABLE_PAGE_SIZE)
            return 0;

        uint64_t rounded = (end + PAGE_MASK) & ~PAGE_MASK;
        if (rounded < end || rounded > USER_TOP) return 0;
        if ((source->flags & EDI_EXECUTABLE_FLAG_EXEC) &&
            header->entry >= source->virtual_address &&
            header->entry < end)
            entry_is_executable = 1;

        for (uint32_t j = 0; j < out->segment_count; ++j) {
            const editek_elf_segment_t *previous = &out->segments[j];
            uint64_t previous_end =
                previous->virtual_address + previous->memory_size;
            uint64_t previous_rounded =
                (previous_end + PAGE_MASK) & ~PAGE_MASK;
            if (source->virtual_address < previous_rounded &&
                rounded > previous->virtual_address)
                return 0;
        }

        editek_elf_segment_t *destination =
            &out->segments[out->segment_count++];
        destination->offset = source->file_offset;
        destination->virtual_address = source->virtual_address;
        destination->file_size = source->file_size;
        destination->memory_size = source->memory_size;
        destination->flags = source->flags;
    }
    return out->segment_count && entry_is_executable;
}

static int load_validated_image(editek_process_t *process,
                                const void *image,
                                const editek_elf_image_info_t *info,
                                uint64_t stack_top,
                                editek_elf_loaded_image_t *out) {
    if (!process || !process->address_space.initialized || !out || !info ||
        (stack_top & PAGE_MASK) ||
        stack_top < USER_MIN + EDI_ELF_STACK_PAGES * VMM_PAGE_SIZE ||
        stack_top >= USER_TOP)
        return 0;

    uint64_t stack_base =
        stack_top - EDI_ELF_STACK_PAGES * VMM_PAGE_SIZE;
    uint64_t page_capacity = EDI_ELF_STACK_PAGES;
    uint64_t heap_base = USER_MIN;

    for (uint32_t i = 0; i < info->segment_count; ++i) {
        const editek_elf_segment_t *segment = &info->segments[i];
        uint64_t end = segment->virtual_address + segment->memory_size;
        uint64_t rounded = (end + PAGE_MASK) & ~PAGE_MASK;
        if (segment->virtual_address < stack_top && rounded > stack_base)
            return 0;
        if (rounded > heap_base) heap_base = rounded;

        uint64_t pages = (rounded - segment->virtual_address) /
                         VMM_PAGE_SIZE;
        if (pages > MAX_MAPPED_PAGES - page_capacity)
            return 0;
        page_capacity += pages;
    }

    uint64_t heap_limit = stack_base - VMM_PAGE_SIZE;
    if (heap_base >= heap_limit) return 0;
    uint64_t maximum_heap = 64ULL * 1024ULL * 1024ULL;
    if (heap_limit - heap_base > maximum_heap)
        heap_limit = heap_base + maximum_heap;

    if (page_capacity > SIZE_MAX / sizeof(uint64_t)) return 0;
    uint64_t *mapped = kmalloc((size_t)page_capacity * sizeof(*mapped));
    if (!mapped) return 0;

    size_t mapped_count = 0;
    const uint8_t *bytes = image;

    for (uint32_t i = 0; i < info->segment_count; ++i) {
        const editek_elf_segment_t *segment = &info->segments[i];
        uint64_t end = segment->virtual_address + segment->memory_size;
        uint64_t rounded = (end + PAGE_MASK) & ~PAGE_MASK;
        uint64_t flags = VMM_PAGE_USER;
        if (segment->flags & EDI_EXECUTABLE_FLAG_WRITE)
            flags |= VMM_PAGE_WRITABLE;
        if (!(segment->flags & EDI_EXECUTABLE_FLAG_EXEC))
            flags |= VMM_PAGE_NO_EXEC;

        for (uint64_t va = segment->virtual_address; va < rounded;
             va += VMM_PAGE_SIZE) {
            if (mapped_count >= page_capacity ||
                !editek_as_map_owned(&process->address_space, va, flags))
                goto fail;
            mapped[mapped_count++] = va;
            if (!zero_user_page(process, va)) goto fail;
        }

        uint64_t copied = 0;
        while (copied < segment->file_size) {
            uint64_t va = segment->virtual_address + copied;
            uint64_t physical = 0, page_flags = 0;
            if (!editek_as_translate(&process->address_space, va,
                                     &physical, &page_flags) ||
                !(page_flags & VMM_PAGE_USER))
                goto fail;

            void *page = process->address_space.vmm.phys_to_virt(
                process->address_space.vmm.context,
                physical & ~PAGE_MASK);
            if (!page) goto fail;

            size_t offset = (size_t)(va & PAGE_MASK);
            size_t chunk = (size_t)(VMM_PAGE_SIZE - offset);
            if ((uint64_t)chunk > segment->file_size - copied)
                chunk = (size_t)(segment->file_size - copied);
            for (size_t k = 0; k < chunk; ++k)
                ((uint8_t *)page)[offset + k] =
                    bytes[segment->offset + copied + k];
            copied += chunk;
        }
    }

    for (uint64_t va = stack_base; va < stack_top; va += VMM_PAGE_SIZE) {
        if (mapped_count >= page_capacity ||
            !editek_as_map_owned(&process->address_space, va,
                                 VMM_PAGE_USER | VMM_PAGE_WRITABLE |
                                 VMM_PAGE_NO_EXEC))
            goto fail;
        mapped[mapped_count++] = va;
        if (!zero_user_page(process, va)) goto fail;
    }

    process->user_heap_base = heap_base;
    process->user_heap_break = heap_base;
    process->user_heap_limit = heap_limit;
    out->entry = info->entry;
    out->stack_top = stack_top;
    out->segment_count = info->segment_count;
    kfree(mapped);
    return 1;

fail:
    while (mapped_count)
        (void)editek_as_unmap_owned(&process->address_space,
                                    mapped[--mapped_count]);
    kfree(mapped);
    return 0;
}

int editek_elf_load(editek_process_t *process, const void *image,
                    size_t size, uint64_t stack_top,
                    editek_elf_loaded_image_t *out) {
    editek_elf_image_info_t info;
    if (!editek_elf_validate(image, size, &info)) return 0;
    return load_validated_image(process, image, &info, stack_top, out);
}

int editek_executable_load(editek_process_t *process, const void *image,
                           size_t size, uint64_t stack_top,
                           editek_elf_loaded_image_t *out) {
    editek_elf_image_info_t info;
    if (!editek_executable_validate(image, size, &info)) return 0;
    return load_validated_image(process, image, &info, stack_top, out);
}

static void app_launch_abandon_process(const editek_app_launch_ops_t *ops,
                                      editek_process_t *process) {
 if(!ops||!process) return;
 uint32_t pid=process->pid;
 (void)ops->exit_process(ops->context,process,-1);
 (void)ops->reap_process(ops->context,pid);
}

int editek_app_launch(const editek_app_launch_ops_t *ops,
                      const editek_app_launch_config_t *config,
                      int node_id, size_t file_size, uint32_t *process_id) {
 if(process_id) *process_id=0;
 if(!ops||!config||node_id<0||!ops->allocate||!ops->deallocate||
    !ops->read_file||!ops->create_process||!ops->load_image||
    !ops->create_thread||!ops->exit_process||!ops->reap_process||
    !config->process_name||!config->thread_name||!config->thread_entry)
  return 0;
 size_t image_limit=config->max_image_size;
 if(!image_limit||image_limit>MAX_IMAGE) image_limit=MAX_IMAGE;
 if(file_size<sizeof(ehdr_t)||file_size>image_limit) return 0;

 void *image=ops->allocate(ops->context,file_size);
 if(!image) return 0;
 size_t bytes_read=0;
 if(!ops->read_file(ops->context,node_id,0,image,file_size,&bytes_read)||
    bytes_read!=file_size) {
  ops->deallocate(ops->context,image);
  return 0;
 }

 editek_process_t *process=ops->create_process(
     ops->context,config->parent_pid,config->process_name);
 if(!process) {
  ops->deallocate(ops->context,image);
  return 0;
 }

 editek_elf_loaded_image_t loaded={0};
 int loaded_ok=ops->load_image(ops->context,process,image,file_size,
                               config->stack_top,&loaded);
 ops->deallocate(ops->context,image);
 if(!loaded_ok || !loaded.entry || loaded.entry>=USER_TOP ||
    !loaded.stack_top || loaded.stack_top!=config->stack_top ||
    (loaded.stack_top&(VMM_PAGE_SIZE-1u)) ||
    !loaded.segment_count ||
    loaded.segment_count>EDI_ELF_MAX_LOAD_SEGMENTS) {
  app_launch_abandon_process(ops,process);
  return 0;
 }

 editek_app_thread_context_t *thread_context=
     (editek_app_thread_context_t *)ops->allocate(
         ops->context,sizeof(*thread_context));
 if(!thread_context) {
  app_launch_abandon_process(ops,process);
  return 0;
 }
 thread_context->entry=loaded.entry;
 thread_context->stack_top=loaded.stack_top;
 if(!ops->create_thread(ops->context,process->pid,config->thread_name,
                        config->thread_entry,thread_context)) {
  ops->deallocate(ops->context,thread_context);
  app_launch_abandon_process(ops,process);
  return 0;
 }
 if(process_id) *process_id=process->pid;
 return 1;
}

