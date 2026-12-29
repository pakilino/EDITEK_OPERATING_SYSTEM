#ifndef EDITEK_TASKBAR_H
#define EDITEK_TASKBAR_H

#include <stddef.h>
#include <stdint.h>
#include "window_manager.h"

#define EDI_TASKBAR_START_X 380u
#define EDI_TASKBAR_TILE_WIDTH 32u
#define EDI_TASKBAR_GAP 4u
#define EDI_TASKBAR_RESERVED_RIGHT 80u

size_t edi_taskbar_capacity(uint32_t screen_width);
int edi_taskbar_app_at(const edi_window_manager_t *manager,
                       const uint32_t app_window_ids[7],
                       uint32_t screen_width, uint32_t x);
int edi_taskbar_focus_topmost_app(edi_window_manager_t *manager,
                                  const uint32_t app_window_ids[7]);

#endif
