#ifndef EDITEK_ELF_LOADER_H
#define EDITEK_ELF_LOADER_H
#include <stddef.h>
#include <stdint.h>
#include "process.h"
#define EDI_ELF_MAX_LOAD_SEGMENTS 16u
#define EDI_ELF_STACK_PAGES 4u
typedef struct { uint64_t entry,stack_top; uint32_t segment_count; } editek_elf_loaded_image_t;
typedef struct { uint64_t offset,virtual_address,file_size,memory_size,flags; } editek_elf_segment_t;
typedef struct { uint64_t entry; uint32_t segment_count; editek_elf_segment_t segments[EDI_ELF_MAX_LOAD_SEGMENTS]; } editek_elf_image_info_t;
/* Static ELF64 ET_EXEC subset: page-aligned PT_LOAD, no dynamic linker or W+X. */
int editek_elf_validate(const void *,size_t,editek_elf_image_info_t *);
int editek_executable_validate(const void *,size_t,editek_elf_image_info_t *);
uint64_t editek_executable_checksum(const void *,size_t);
int editek_elf_load(editek_process_t *,const void *,size_t,uint64_t,editek_elf_loaded_image_t *);
int editek_executable_load(editek_process_t *,const void *,size_t,uint64_t,editek_elf_loaded_image_t *);
#endif
