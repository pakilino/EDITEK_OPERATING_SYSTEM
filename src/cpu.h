#ifndef EDITEK_CPU_H
#define EDITEK_CPU_H

#include <stdint.h>

typedef struct {
    char vendor[13];
    uint32_t max_basic_leaf;
    uint32_t max_extended_leaf;
    uint32_t family;
    uint32_t model;
    uint32_t stepping;
    uint8_t physical_address_bits;
    uint8_t virtual_address_bits;
    uint8_t has_apic;
    uint8_t has_x2apic;
    uint8_t has_nx;
    uint8_t has_long_mode;
    uint8_t has_syscall;
    uint8_t has_sse2;
    uint8_t has_pae;
    uint8_t has_1g_pages;
    uint8_t has_pat;
    uint8_t has_pcid;
    uint8_t has_smep;
    uint8_t has_smap;
    uint8_t has_invariant_tsc;
} editek_cpu_info_t;

/* Reads CPUID only; it does not enable optional CPU features. */
int editek_cpu_detect(editek_cpu_info_t *info);
void editek_cpu_report(const editek_cpu_info_t *info);

#endif
