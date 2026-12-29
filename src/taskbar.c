#include "taskbar.h"

size_t edi_taskbar_capacity(uint32_t screen_width) {
    const uint32_t reserved = EDI_TASKBAR_START_X +
                              EDI_TASKBAR_RESERVED_RIGHT;
    if (screen_width <= reserved) return 0;
    return (size_t)((screen_width - reserved) /
                    (EDI_TASKBAR_TILE_WIDTH + EDI_TASKBAR_GAP));
}

int edi_taskbar_app_at(const edi_window_manager_t *manager,
                       const uint32_t app_window_ids[6],
                       uint32_t screen_width, uint32_t x) {
    if (!manager || !app_window_ids || x < EDI_TASKBAR_START_X ||
        x >= screen_width) return 0;
    size_t capacity = edi_taskbar_capacity(screen_width);
    size_t slot = 0;
    for (int app = 1; app <= 5; ++app) {
        uint32_t id = app_window_ids[app];
        if (!id || !edi_wm_get(manager, id)) continue;
        if (slot >= capacity) return 0;
        uint32_t left = EDI_TASKBAR_START_X +
                        (uint32_t)(slot * (EDI_TASKBAR_TILE_WIDTH +
                                           EDI_TASKBAR_GAP));
        if (x >= left && x < left + EDI_TASKBAR_TILE_WIDTH)
            return app;
        if (x < left + EDI_TASKBAR_TILE_WIDTH + EDI_TASKBAR_GAP)
            return 0;
        ++slot;
    }
    return 0;
}
