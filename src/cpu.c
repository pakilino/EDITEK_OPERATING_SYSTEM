#include "cpu.h"
#include "paging.h"
#include <stddef.h>

#if !defined(__x86_64__)
#error "EDITEK CPU discovery currently targets x86_64."
#endif

extern void boot_diag(const char *message);

static void cpuid(uint32_t leaf, uint32_t subleaf,
                  uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile ("cpuid"
        : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(leaf), "c"(subleaf));
    if (a) *a = eax;
    if (b) *b = ebx;
    if (c) *c = ecx;
    if (d) *d = edx;
}

static int bit(uint32_t value, unsigned index) {
    return (int)((value >> index) & 1u);
}

int editek_cpu_detect(editek_cpu_info_t *info) {
    if (!info) return 0;
    for (size_t i = 0; i < sizeof(*info); ++i)
        ((uint8_t *)info)[i] = 0;

    uint32_t a, b, c, d;
    cpuid(0, 0, &a, &b, &c, &d);
    info->max_basic_leaf = a;
    const uint32_t vendor_words[3] = { b, d, c };
    for (unsigned word = 0; word < 3; ++word)
        for (unsigned byte = 0; byte < 4; ++byte)
            info->vendor[word * 4 + byte] =
                (char)(vendor_words[word] >> (byte * 8));
    info->vendor[12] = '\0';
    if (a < 1) return 0;

    cpuid(1, 0, &a, &b, &c, &d);
    uint32_t base_family = (a >> 8) & 0xFu;
    uint32_t base_model = (a >> 4) & 0xFu;
    uint32_t ext_family = (a >> 20) & 0xFFu;
    uint32_t ext_model = (a >> 16) & 0xFu;
    info->stepping = a & 0xFu;
    info->family = base_family == 0xFu ? base_family + ext_family : base_family;
    info->model = (base_family == 0x6u || base_family == 0xFu)
                    ? (ext_model << 4) | base_model : base_model;
    info->has_pae = (uint8_t)bit(d, 6);
    info->has_pat = (uint8_t)bit(d, 16);
    info->has_fpu = (uint8_t)bit(d, 0);
    info->has_apic = (uint8_t)bit(d, 9);
    info->has_fxsr = (uint8_t)bit(d, 24);
    info->has_sse = (uint8_t)bit(d, 25);
    info->has_sse2 = (uint8_t)bit(d, 26);
    info->has_xsave = (uint8_t)bit(c, 26);
    info->has_avx = (uint8_t)bit(c, 28);
    info->has_pcid = (uint8_t)bit(c, 17);
    info->has_x2apic = (uint8_t)bit(c, 21);
    info->has_smep = 0;
    info->has_smap = 0;

    cpuid(0x80000000u, 0, &a, 0, 0, 0);
    info->max_extended_leaf = a;
    if (a >= 0x80000001u) {
        cpuid(0x80000001u, 0, &a, &b, &c, &d);
        info->has_syscall = (uint8_t)bit(d, 11);
        info->has_nx = (uint8_t)bit(d, 20);
        info->has_1g_pages = (uint8_t)bit(d, 26);
        info->has_long_mode = (uint8_t)bit(d, 29);
    }
    if (info->max_extended_leaf >= 0x80000007u) {
        cpuid(0x80000007u, 0, &a, &b, &c, &d);
        info->has_invariant_tsc = (uint8_t)bit(d, 8);
    }
    if (info->max_extended_leaf >= 0x80000008u) {
        cpuid(0x80000008u, 0, &a, &b, &c, &d);
        info->physical_address_bits = (uint8_t)(a & 0xFFu);
        info->virtual_address_bits = (uint8_t)((a >> 8) & 0xFFu);
    }

    /* Leaf 7 carries SMEP/SMAP on supported processors. */
    if (info->max_basic_leaf >= 7) {
        cpuid(7, 0, &a, &b, &c, &d);
        info->has_smep = (uint8_t)bit(b, 7);
        info->has_smap = (uint8_t)bit(b, 20);
    }
    return info->has_long_mode != 0;
}


int editek_cpu_enable_nx(const editek_cpu_info_t *info) {
    if (!info || !info->has_nx) {
        vmm_set_nx_enabled(0);
        return 0;
    }
    uint32_t lo, hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000080u));
    uint64_t efer = ((uint64_t)hi << 32) | lo;
    efer |= (1ULL << 11); /* EFER.NXE */
    lo = (uint32_t)efer;
    hi = (uint32_t)(efer >> 32);
    __asm__ volatile ("wrmsr" :: "c"(0xC0000080u), "a"(lo), "d"(hi) : "memory");
    __asm__ volatile ("mfence" ::: "memory");
    vmm_set_nx_enabled(1);
    return 1;
}

void editek_cpu_report(const editek_cpu_info_t *info) {
    if (!info) return;
    boot_diag("EDITEK CPU: CPUID DISCOVERY COMPLETE\r\n");
    boot_diag("EDITEK CPU: VENDOR ");
    boot_diag(info->vendor);
    boot_diag("\r\n");
    boot_diag(info->has_long_mode ? "EDITEK CPU: LONG MODE SUPPORTED\r\n"
                                  : "EDITEK CPU: LONG MODE NOT REPORTED\r\n");
    boot_diag(info->has_nx ? "EDITEK CPU: NX SUPPORTED\r\n"
                           : "EDITEK CPU: NX NOT SUPPORTED\r\n");
    boot_diag(info->has_apic ? "EDITEK CPU: APIC SUPPORTED\r\n"
                             : "EDITEK CPU: APIC NOT REPORTED\r\n");
    boot_diag(info->has_fpu ? "EDITEK CPU: X87 FPU SUPPORTED\r\n"
                            : "EDITEK CPU: X87 FPU NOT REPORTED\r\n");
    boot_diag(info->has_fxsr ? "EDITEK CPU: FXSAVE/FXRSTOR SUPPORTED\r\n"
                             : "EDITEK CPU: FXSAVE/FXRSTOR NOT REPORTED\r\n");
    boot_diag(info->has_xsave ? "EDITEK CPU: XSAVE SUPPORTED\r\n"
                             : "EDITEK CPU: XSAVE NOT REPORTED\r\n");
    boot_diag(info->has_sse2 ? "EDITEK CPU: SSE2 SUPPORTED\r\n"
                             : "EDITEK CPU: SSE2 NOT REPORTED\r\n");
}
