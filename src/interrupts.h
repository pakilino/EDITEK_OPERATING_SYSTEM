#ifndef EDITEK_INTERRUPTS_H
#define EDITEK_INTERRUPTS_H

/* Build GDT/TSS/IDT descriptors and exception stacks without loading them. */
int editek_interrupt_tables_prepare(void);

#endif
