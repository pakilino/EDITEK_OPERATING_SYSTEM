#ifndef EDITEK_WINDOW_MANAGER_H
#define EDITEK_WINDOW_MANAGER_H

#include <stdint.h>

#define EDI_WM_MAX_WINDOWS 16u
#define EDI_WM_MIN_WIDTH 120u
#define EDI_WM_MIN_HEIGHT 80u

typedef struct {
    uint32_t id;
    uint32_t x, y, width, height;
    uint32_t restore_x, restore_y, restore_width, restore_height;
    uint32_t z_order;
    uint8_t used;
    uint8_t visible;
    uint8_t minimized;
    uint8_t maximized;
} edi_window_t;

typedef struct {
    uint32_t screen_width;
    uint32_t screen_height;
    uint32_t next_id;
    uint32_t next_z_order;
    edi_window_t windows[EDI_WM_MAX_WINDOWS];
} edi_window_manager_t;

void edi_wm_init(edi_window_manager_t *manager,
                 uint32_t screen_width, uint32_t screen_height);
int edi_wm_create(edi_window_manager_t *manager,
                  uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                  uint32_t *window_id);
int edi_wm_destroy(edi_window_manager_t *manager, uint32_t window_id);
int edi_wm_focus(edi_window_manager_t *manager, uint32_t window_id);
int edi_wm_move(edi_window_manager_t *manager, uint32_t window_id,
                uint32_t x, uint32_t y);
int edi_wm_resize(edi_window_manager_t *manager, uint32_t window_id,
                  uint32_t width, uint32_t height);
int edi_wm_minimize(edi_window_manager_t *manager, uint32_t window_id);
int edi_wm_maximize(edi_window_manager_t *manager, uint32_t window_id);
int edi_wm_restore(edi_window_manager_t *manager, uint32_t window_id);
int32_t edi_wm_hit_test(const edi_window_manager_t *manager,
                        uint32_t x, uint32_t y);
const edi_window_t *edi_wm_get(const edi_window_manager_t *manager,
                               uint32_t window_id);

#endif
