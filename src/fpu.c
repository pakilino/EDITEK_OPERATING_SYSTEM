#include "fpu.h"
#include <stddef.h>
_Static_assert(sizeof(editek_fpu_state_t) == EDI_FPU_STATE_SIZE,
               "FPU save area must match the FXSAVE format");
_Static_assert(__alignof__(editek_fpu_state_t) >= 16,
               "FPU save area must be 16-byte aligned");
int editek_fpu_enable(const editek_cpu_info_t *info) {
    if (!info || !info->has_fpu || !info->has_fxsr) return 0;
    uint64_t cr0, cr4;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~((1ULL << 2) | (1ULL << 3));
    cr0 |= (1ULL << 1) | (1ULL << 5);
    __asm__ volatile ("mov %0, %%cr0" :: "r"(cr0) : "memory");
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ULL << 9);
    if (info->has_sse) cr4 |= (1ULL << 10);
    __asm__ volatile ("mov %0, %%cr4" :: "r"(cr4) : "memory");
    __asm__ volatile ("fninit" ::: "memory");
    const uint32_t default_mxcsr = 0x1F80u;
    __asm__ volatile ("ldmxcsr %0" :: "m"(default_mxcsr) : "memory");
    return 1;
}
void editek_fpu_state_init(editek_fpu_state_t *state) {
    if (!state) return;
    for (size_t i = 0; i < EDI_FPU_STATE_SIZE; ++i) state->bytes[i] = 0u;
    state->bytes[0] = 0x7Fu; state->bytes[1] = 0x03u;
    state->bytes[24] = 0x80u; state->bytes[25] = 0x1Fu;
    state->bytes[28] = 0xBFu; state->bytes[29] = 0xFFu;
}
void editek_fpu_state_capture(editek_fpu_state_t *state) {
    if (!state) return;
    __asm__ volatile ("fxsave64 (%0)" :: "r"(state->bytes) : "memory");
}
