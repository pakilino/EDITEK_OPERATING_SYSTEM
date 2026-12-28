#ifndef EDITEK_FPU_H
#define EDITEK_FPU_H
#include <stdint.h>
#include "cpu.h"
#define EDI_FPU_STATE_SIZE 512u
typedef struct __attribute__((aligned(16))) {
    uint8_t bytes[EDI_FPU_STATE_SIZE];
} editek_fpu_state_t;
int editek_fpu_enable(const editek_cpu_info_t *info);
void editek_fpu_state_init(editek_fpu_state_t *state);
void editek_fpu_state_capture(editek_fpu_state_t *state);
#endif
