#include "fpu.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern void editek_context_switch(uint64_t **old_stack, uint64_t *new_stack,
                                  void *old_fpu_state,
                                  const void *new_fpu_state);

static editek_fpu_state_t main_fpu __attribute__((aligned(16)));
static editek_fpu_state_t worker_a_fpu __attribute__((aligned(16)));
static editek_fpu_state_t worker_b_fpu __attribute__((aligned(16)));
static uint8_t main_stack[8192] __attribute__((aligned(16)));
static uint8_t worker_a_stack[8192] __attribute__((aligned(16)));
static uint8_t worker_b_stack[8192] __attribute__((aligned(16)));
static uint64_t *main_rsp;
static uint64_t *worker_a_rsp;
static uint64_t *worker_b_rsp;
static volatile int worker_a_started;
static volatile int worker_b_started;
static volatile int worker_a_verified;
static volatile int worker_b_verified;
static const uint64_t pattern_a[2] __attribute__((aligned(16))) = {
    0x1122334455667788ULL, 0xA1B2C3D4E5F60718ULL
};
static const uint64_t pattern_b[2] __attribute__((aligned(16))) = {
    0x8877665544332211ULL, 0x1807F6E5D4C3B2A1ULL
};

static uint64_t *prepare_stack(uint8_t *stack, size_t size,
                               void (*entry)(void)) {
    uintptr_t top = (uintptr_t)(stack + size);
    uint64_t *frame = (uint64_t *)(top - 8u * sizeof(uint64_t));
    for (size_t i = 0; i < 6u; ++i) frame[i] = 0u;
    frame[6] = (uint64_t)(uintptr_t)entry;
    frame[7] = 0u;
    return frame;
}

static void set_xmm0(const uint64_t pattern[2]) {
    __asm__ volatile ("movdqu %0, %%xmm0" :: "m"(*(const uint64_t (*)[2])pattern)
                      : "xmm0");
}

static void verify_xmm0(const uint64_t expected[2], volatile int *result) {
    uint64_t observed[2] __attribute__((aligned(16)));
    __asm__ volatile ("movdqu %%xmm0, %0" : "=m"(observed) :: "memory");
    if (observed[0] == expected[0] && observed[1] == expected[1])
        *result = 1;
}

static void worker_a(void) {
    set_xmm0(pattern_a);
    worker_a_started = 1;
    editek_context_switch(&worker_a_rsp, main_rsp,
                          &worker_a_fpu, &main_fpu);
    verify_xmm0(pattern_a, &worker_a_verified);
    editek_context_switch(&worker_a_rsp, main_rsp,
                          &worker_a_fpu, &main_fpu);
    for (;;) { }
}

static void worker_b(void) {
    set_xmm0(pattern_b);
    worker_b_started = 1;
    editek_context_switch(&worker_b_rsp, main_rsp,
                          &worker_b_fpu, &main_fpu);
    verify_xmm0(pattern_b, &worker_b_verified);
    editek_context_switch(&worker_b_rsp, main_rsp,
                          &worker_b_fpu, &main_fpu);
    for (;;) { }
}

int main(void) {
    editek_fpu_state_init(&worker_a_fpu);
    editek_fpu_state_init(&worker_b_fpu);
    editek_fpu_state_capture(&main_fpu);
    worker_a_rsp = prepare_stack(worker_a_stack, sizeof(worker_a_stack),
                                 worker_a);
    worker_b_rsp = prepare_stack(worker_b_stack, sizeof(worker_b_stack),
                                 worker_b);

    editek_context_switch(&main_rsp, worker_a_rsp,
                          &main_fpu, &worker_a_fpu);
    assert(worker_a_started && !worker_a_verified);
    editek_context_switch(&main_rsp, worker_b_rsp,
                          &main_fpu, &worker_b_fpu);
    assert(worker_b_started && !worker_b_verified);
    editek_context_switch(&main_rsp, worker_a_rsp,
                          &main_fpu, &worker_a_fpu);
    assert(worker_a_verified);
    editek_context_switch(&main_rsp, worker_b_rsp,
                          &main_fpu, &worker_b_fpu);
    assert(worker_b_verified);
    puts("EDITEK FPU CONTEXT SWITCH TEST: PASS");
    return 0;
}
