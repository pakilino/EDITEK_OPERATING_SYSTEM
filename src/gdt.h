#ifndef EDITEK_GDT_H
#define EDITEK_GDT_H

#include <stdint.h>

/* Selectors are part of the kernel/user ABI. */
#define EDITEK_KERNEL_CODE_SELECTOR 0x08u
#define EDITEK_KERNEL_DATA_SELECTOR 0x10u
#define EDITEK_USER_DATA_SELECTOR   0x18u
#define EDITEK_USER_CODE_SELECTOR   0x20u
#define EDITEK_TSS_SELECTOR         0x28u

/* Installs EDITEK's GDT and loads its 64-bit TSS. Must run before IDT setup. */
int editek_gdt_init(void);

/* Set the ring-3-to-ring-0 stack used by the CPU on privilege transitions. */
int editek_tss_set_kernel_stack(uint64_t stack_top);
uint64_t editek_tss_kernel_stack(void);

#endif
