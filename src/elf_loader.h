#ifndef EDITEK_ELF_LOADER_H
#define EDITEK_ELF_LOADER_H
#include <stddef.h>
#include <stdint.h>
#include "process.h"
#include "executable_format.h"
#define EDI_ELF_MAX_LOAD_SEGMENTS 16u
#define EDI_ELF_STACK_PAGES 4u
typedef struct { uint64_t entry,stack_top; uint32_t segment_count; } editek_elf_loaded_image_t;
typedef struct { uint64_t offset,virtual_address,file_size,memory_size,flags; } editek_elf_segment_t;
typedef struct { uint64_t entry; uint32_t segment_count; editek_elf_segment_t segments[EDI_ELF_MAX_LOAD_SEGMENTS]; } editek_elf_image_info_t;

typedef struct {
    uint64_t entry;
    uint64_t stack_top;
} editek_app_thread_context_t;

typedef struct {
    void *context;
    void *(*allocate)(void *context, size_t size);
    void (*deallocate)(void *context, void *memory);
    int (*read_file)(void *context, int node_id, uint64_t offset,
                     void *buffer, size_t length, size_t *bytes_read);
    editek_process_t *(*create_process)(void *context, uint32_t parent_pid,
                                        const char *name);
    int (*load_image)(void *context, editek_process_t *process,
                      const void *image, size_t size, uint64_t stack_top,
                      editek_elf_loaded_image_t *loaded);
    int (*create_thread)(void *context, uint32_t process_id,
                         const char *name, void (*entry)(void *), void *argument);
    int (*exit_process)(void *context, editek_process_t *process, int32_t code);
    int (*reap_process)(void *context, uint32_t process_id);
} editek_app_launch_ops_t;

typedef struct {
    uint32_t parent_pid;
    size_t max_image_size;
    uint64_t stack_top;
    const char *process_name;
    const char *thread_name;
    void (*thread_entry)(void *argument);
} editek_app_launch_config_t;

/* Static ELF64 ET_EXEC subset: page-aligned PT_LOAD, no dynamic linker or W+X. */
int editek_elf_validate(const void *,size_t,editek_elf_image_info_t *);
int editek_executable_validate(const void *,size_t,editek_elf_image_info_t *);
uint64_t editek_executable_checksum(const void *,size_t);
int editek_elf_load(editek_process_t *,const void *,size_t,uint64_t,editek_elf_loaded_image_t *);
int editek_executable_load(editek_process_t *,const void *,size_t,uint64_t,editek_elf_loaded_image_t *);
int editek_app_launch(const editek_app_launch_ops_t *,
                      const editek_app_launch_config_t *,
                      int node_id, size_t file_size, uint32_t *process_id);
#endif
