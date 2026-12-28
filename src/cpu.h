#ifndef EDITEK_CPU_H
#define EDITEK_CPU_H
#include <stdint.h>
typedef struct {
 char vendor[13]; uint32_t max_basic_leaf,max_extended_leaf,family,model,stepping;
 uint8_t physical_address_bits,virtual_address_bits,has_apic,has_x2apic,has_nx,has_long_mode,has_syscall,has_fpu,has_fxsr,has_sse,has_sse2,has_xsave,has_avx,has_pae,has_1g_pages,has_pat,has_pcid,has_smep,has_smap,has_invariant_tsc;
} editek_cpu_info_t;
int editek_cpu_detect(editek_cpu_info_t *info);
void editek_cpu_report(const editek_cpu_info_t *info);
/* Enables EFER.NXE only after CPUID has confirmed processor support. */
int editek_cpu_enable_nx(const editek_cpu_info_t *info);
#endif