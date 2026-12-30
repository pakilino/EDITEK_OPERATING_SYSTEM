#include "paging.h"
#define MASK 0x000ffffffffff000ULL
#define HUGE (1ULL<<7)
#define NX VMM_PAGE_NO_EXEC
#define ALLOWED (VMM_PAGE_WRITABLE|VMM_PAGE_USER|VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE|VMM_PAGE_NO_EXEC)
static int nx_active;
void vmm_set_nx_enabled(int enabled){nx_active=enabled!=0;}
int vmm_nx_enabled(void){return nx_active;}
static int canon(uint64_t a){uint64_t u=a>>48;return ((a&(1ULL<<47))==0)?u==0:u==0xffff;}
static uint64_t*tab(vmm_space_t*s,uint64_t p){return (uint64_t*)s->phys_to_virt(s->context,p);}
static uint64_t *child(vmm_space_t *s, uint64_t *table, unsigned index,
                         uint64_t flags, uint64_t *created_physical) {
    uint64_t entry = table[index];
    *created_physical = 0;

    if (!(entry & VMM_PAGE_PRESENT)) {
        uint64_t physical = s->alloc_page(s->context);
        if (!physical || (physical & 4095) || (physical & ~MASK)) {
            if (physical) s->free_page(s->context, physical);
            return 0;
        }

        uint64_t *next = tab(s, physical);
        if (!next) {
            s->free_page(s->context, physical);
            return 0;
        }
        for (unsigned i = 0; i < 512; ++i) next[i] = 0;

        table[index] = (physical & MASK) | 3 | (flags & VMM_PAGE_USER);
        *created_physical = physical;
        return next;
    }

    if (entry & HUGE) return 0;

    uint64_t required = flags & (VMM_PAGE_WRITABLE | VMM_PAGE_USER);
    uint64_t missing = required & ~entry;
    if (missing) table[index] = entry | missing;
    return tab(s, (entry | missing) & MASK);
}

static void rollback_path(vmm_space_t *s, uint64_t **parents,
                          const unsigned *indices, const uint64_t *original,
                          const uint64_t *created, unsigned count) {
    while (count) {
        --count;
        if (!parents[count]) continue;
        parents[count][indices[count]] = original[count];
        if (created[count])
            s->free_page(s->context, created[count]);
    }
}
int vmm_space_init(vmm_space_t*s,uint64_t r,void*c,vmm_alloc_page_fn a,vmm_free_page_fn f,vmm_phys_to_virt_fn v,vmm_invalidate_fn inv){if(!s||!r||(r&4095)||(r&~MASK)||!a||!f||!v||!v(c,r))return 0;s->root_physical=r;s->context=c;s->alloc_page=a;s->free_page=f;s->phys_to_virt=v;s->invalidate=inv;return 1;}
int vmm_map_page(vmm_space_t *s, uint64_t va, uint64_t pa, uint64_t flags) {
    if (!s || !canon(va) || (va & 4095) || (pa & 4095) ||
        (pa & ~MASK) || (flags & ~ALLOWED) || ((flags & NX) && !nx_active))
        return 0;

    uint64_t *table = tab(s, s->root_physical);
    if (!table) return 0;

    const unsigned indices[3] = {
        (unsigned)((va >> 39) & 511),
        (unsigned)((va >> 30) & 511),
        (unsigned)((va >> 21) & 511)
    };
    uint64_t *parents[3] = { 0, 0, 0 };
    uint64_t original[3] = { 0, 0, 0 };
    uint64_t created[3] = { 0, 0, 0 };

    for (unsigned level = 0; level < 3; ++level) {
        parents[level] = table;
        original[level] = table[indices[level]];
        table = child(s, table, indices[level], flags, &created[level]);
        if (!table) {
            rollback_path(s, parents, indices, original, created, level + 1);
            return 0;
        }
    }

    unsigned leaf = (unsigned)((va >> 12) & 511);
    if (table[leaf] & VMM_PAGE_PRESENT) {
        rollback_path(s, parents, indices, original, created, 3);
        return 0;
    }

    table[leaf] = (pa & MASK) | VMM_PAGE_PRESENT | flags;
    if (s->invalidate) s->invalidate(s->context, va);
    return 1;
}
int vmm_map_mmio_range(vmm_space_t *s, uint64_t virtual_base,
                       uint64_t physical_base, uint64_t length) {
    const uint64_t address_limit = MASK + VMM_PAGE_SIZE;
    if (!s || !virtual_base || !physical_base || !length ||
        (virtual_base & (VMM_PAGE_SIZE - 1)) ||
        (physical_base & (VMM_PAGE_SIZE - 1)) ||
        length > UINT64_MAX - (VMM_PAGE_SIZE - 1))
        return 0;

    uint64_t mapped_length =
        (length + VMM_PAGE_SIZE - 1) & ~(VMM_PAGE_SIZE - 1);
    if (!mapped_length || physical_base >= address_limit ||
        mapped_length > address_limit - physical_base ||
        mapped_length > UINT64_MAX - virtual_base)
        return 0;

    uint64_t last_virtual = virtual_base + mapped_length - VMM_PAGE_SIZE;
    if (!canon(virtual_base) || !canon(last_virtual) ||
        (virtual_base >> 48) != (last_virtual >> 48))
        return 0;

    uint64_t flags = VMM_PAGE_WRITABLE |
                     VMM_PAGE_WRITE_THROUGH |
                     VMM_PAGE_CACHE_DISABLE;
    if (nx_active) flags |= VMM_PAGE_NO_EXEC;

    uint64_t mapped_pages = mapped_length / VMM_PAGE_SIZE;
    uint64_t mapped = 0;
    for (; mapped < mapped_pages; ++mapped) {
        uint64_t offset = mapped * VMM_PAGE_SIZE;
        if (!vmm_map_page(s, virtual_base + offset,
                          physical_base + offset, flags))
            break;
    }
    if (mapped != mapped_pages) {
        while (mapped) {
            --mapped;
            (void)vmm_unmap_page(s, virtual_base + mapped * VMM_PAGE_SIZE);
        }
        return 0;
    }
    return 1;
}

int vmm_unmap_page(vmm_space_t*s,uint64_t va){if(!s||!canon(va)||(va&4095))return 0;uint64_t*t=tab(s,s->root_physical);if(!t)return 0;unsigned x[4]={(va>>39)&511,(va>>30)&511,(va>>21)&511,(va>>12)&511};for(unsigned l=0;l<3;l++){uint64_t e=t[x[l]];if(!(e&1)||(e&HUGE))return 0;t=tab(s,e&MASK);if(!t)return 0;}if(!(t[x[3]]&1))return 0;t[x[3]]=0;if(s->invalidate)s->invalidate(s->context,va);return 1;}
int vmm_translate(vmm_space_t*s,uint64_t va,uint64_t*pa,uint64_t*f){if(!s||!canon(va))return 0;uint64_t*t=tab(s,s->root_physical);if(!t)return 0;unsigned x[4]={(va>>39)&511,(va>>30)&511,(va>>21)&511,(va>>12)&511};uint64_t eff=6;int no_exec=0;for(unsigned l=0;l<4;l++){uint64_t e=t[x[l]];if(!(e&1))return 0;eff&=e|~6ULL;if(e&NX)no_exec=1;if(l<3){if(e&HUGE)return 0;t=tab(s,e&MASK);if(!t)return 0;}else{if(pa)*pa=(e&MASK)|(va&4095);if(f)*f=(eff&6)|(t[x[3]]&(VMM_PAGE_WRITE_THROUGH|VMM_PAGE_CACHE_DISABLE))|(no_exec?NX:0);return 1;}}return 0;}
