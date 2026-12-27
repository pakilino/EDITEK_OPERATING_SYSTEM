#include "address_space.h"
#include <stddef.h>
#include <stdint.h>

#define ENTRY_PRESENT 1ULL
#define ENTRY_USER 4ULL
#define ENTRY_HUGE (1ULL << 7)
#define ADDRESS_MASK 0x000ffffffffff000ULL
#define USER_TOP 0x0000800000000000ULL

static void *page_ptr(vmm_space_t *v, uint64_t p) {
    return v->phys_to_virt(v->context, p);
}
static int zero_page(vmm_space_t *v, uint64_t p) {
    uint64_t *q=(uint64_t *)page_ptr(v,p);
    if(!q) return 0;
    for(unsigned i=0;i<512;i++) q[i]=0;
    return 1;
}
int editek_as_manager_init(editek_as_manager_t *m,const vmm_space_t *k,
                           editek_as_activate_fn activate,void *ctx) {
    if(!m||!k||!k->root_physical||!k->alloc_page||!k->free_page||
       !k->phys_to_virt) return 0;
    m->kernel=*k; m->activate=activate; m->activate_context=ctx;
    m->active_root_physical=k->root_physical;
    return 1;
}
int editek_as_create(editek_as_manager_t *m,editek_address_space_t *s) {
    if(!m||!s) return 0;
    uint64_t root=m->kernel.alloc_page(m->kernel.context);
    if(!root||(root&4095)||(root&~ADDRESS_MASK)) {
        if(root) m->kernel.free_page(m->kernel.context,root);
        return 0;
    }
    if(!zero_page(&m->kernel,root)) {
        m->kernel.free_page(m->kernel.context,root); return 0;
    }
    uint64_t *dst=(uint64_t *)page_ptr(&m->kernel,root);
    uint64_t *src=(uint64_t *)page_ptr(&m->kernel,m->kernel.root_physical);
    if(!dst||!src) { m->kernel.free_page(m->kernel.context,root); return 0; }
    /* Upper-half kernel page-table trees are shared, never owned by a process. */
    for(unsigned i=256;i<512;i++) dst[i]=src[i];
    s->vmm=m->kernel;
    s->vmm.root_physical=root;
    s->manager=m;
    s->initialized=1;
    return 1;
}
int editek_as_map_owned(editek_address_space_t *s,uint64_t va,uint64_t flags) {
    if(!s||!s->initialized||va>=USER_TOP||(va&4095)||
       !(flags&VMM_PAGE_USER)||(flags&VMM_PAGE_NO_EXEC)) return 0;
    uint64_t p=s->vmm.alloc_page(s->vmm.context);
    if(!p||(p&4095)||(p&~ADDRESS_MASK)) {
        if(p) s->vmm.free_page(s->vmm.context,p);
        return 0;
    }
    if(!zero_page(&s->vmm,p)||
       !vmm_map_page(&s->vmm,va,p,flags|VMM_PAGE_USER)) {
        s->vmm.free_page(s->vmm.context,p); return 0;
    }
    return 1;
}
int editek_as_unmap_owned(editek_address_space_t *s,uint64_t va) {
    if(!s||!s->initialized||va>=USER_TOP||(va&4095)) return 0;
    uint64_t p=0,flags=0;
    if(!vmm_translate(&s->vmm,va,&p,&flags)||!(flags&VMM_PAGE_USER)) return 0;
    if(!vmm_unmap_page(&s->vmm,va)) return 0;
    return s->vmm.free_page(s->vmm.context,p&ADDRESS_MASK),1;
}
int editek_as_translate(const editek_address_space_t *s,uint64_t va,
                        uint64_t *p,uint64_t *flags) {
    if(!s||!s->initialized) return 0;
    return vmm_translate((vmm_space_t *)&s->vmm,va,p,flags);
}
int editek_as_activate(editek_address_space_t *s) {
    if(!s||!s->initialized||!s->manager||!s->manager->activate) return 0;
    if(!s->manager->activate(s->manager->activate_context,s->vmm.root_physical)) return 0;
    s->manager->active_root_physical=s->vmm.root_physical;
    return 1;
}
int editek_as_activate_kernel(editek_as_manager_t *m) {
    if(!m||!m->activate) return 0;
    if(!m->activate(m->activate_context,m->kernel.root_physical)) return 0;
    m->active_root_physical=m->kernel.root_physical;
    return 1;
}
static void release_table(vmm_space_t *v,uint64_t physical,unsigned level) {
    uint64_t *t=(uint64_t *)page_ptr(v,physical);
    if(!t) return;
    for(unsigned i=0;i<512;i++) {
        uint64_t e=t[i];
        if(!(e&ENTRY_PRESENT)) continue;
        if(level>1) {
            if(e&ENTRY_HUGE) continue; /* Huge-page ownership is not supported. */
            release_table(v,e&ADDRESS_MASK,level-1);
        } else if(e&ENTRY_USER) {
            v->free_page(v->context,e&ADDRESS_MASK);
        }
        t[i]=0;
    }
    v->free_page(v->context,physical);
}
int editek_as_destroy(editek_address_space_t *s) {
    if(!s||!s->initialized||!s->manager) return 0;
    /* Never free page tables while hardware may still be using this CR3. */
    if(s->manager->active_root_physical==s->vmm.root_physical) return 0;
    uint64_t *root=(uint64_t *)page_ptr(&s->vmm,s->vmm.root_physical);
    if(!root) return 0;
    /* Reclaim only lower-half process-owned page tables and user frames. */
    for(unsigned i=0;i<256;i++) {
        uint64_t e=root[i];
        if((e&ENTRY_PRESENT)&&!(e&ENTRY_HUGE))
            release_table(&s->vmm,e&ADDRESS_MASK,3);
        root[i]=0;
    }
    s->vmm.free_page(s->vmm.context,s->vmm.root_physical);
    s->initialized=0; s->manager=0; s->vmm.root_physical=0;
    return 1;
}
