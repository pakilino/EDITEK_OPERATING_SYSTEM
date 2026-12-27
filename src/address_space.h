#ifndef EDITEK_ADDRESS_SPACE_H
#define EDITEK_ADDRESS_SPACE_H
#include <stdint.h>
#include "paging.h"

typedef int (*editek_as_activate_fn)(void *context, uint64_t root_physical);
typedef struct {
    vmm_space_t kernel;
    editek_as_activate_fn activate;
    void *activate_context;
    uint64_t active_root_physical;
} editek_as_manager_t;
typedef struct {
    vmm_space_t vmm;
    editek_as_manager_t *manager;
    int initialized;
} editek_address_space_t;

int editek_as_manager_init(editek_as_manager_t *manager,
                           const vmm_space_t *kernel,
                           editek_as_activate_fn activate,
                           void *activate_context);
int editek_as_create(editek_as_manager_t *manager,
                     editek_address_space_t *space);
int editek_as_map_owned(editek_address_space_t *space,
                        uint64_t virtual_address, uint64_t flags);
int editek_as_unmap_owned(editek_address_space_t *space,
                          uint64_t virtual_address);
int editek_as_translate(const editek_address_space_t *space,
                        uint64_t virtual_address, uint64_t *physical_address,
                        uint64_t *flags);
int editek_as_activate(editek_address_space_t *space);
int editek_as_activate_kernel(editek_as_manager_t *manager);
int editek_as_destroy(editek_address_space_t *space);
#endif
