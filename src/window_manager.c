#include "window_manager.h"

#include <stddef.h>

static void zero_memory(void *memory, size_t size) {
    unsigned char *bytes = (unsigned char *)memory;
    for (size_t i = 0; i < size; ++i) bytes[i] = 0;
}

static edi_window_t *find_window(edi_window_manager_t *manager, uint32_t id) {
    if (!manager || !id) return NULL;
    for (size_t i = 0; i < EDI_WM_MAX_WINDOWS; ++i)
        if (manager->windows[i].used && manager->windows[i].id == id)
            return &manager->windows[i];
    return NULL;
}

static const edi_window_t *find_window_const(const edi_window_manager_t *manager,
                                              uint32_t id) {
    if (!manager || !id) return NULL;
    for (size_t i = 0; i < EDI_WM_MAX_WINDOWS; ++i)
        if (manager->windows[i].used && manager->windows[i].id == id)
            return &manager->windows[i];
    return NULL;
}

static uint32_t clamp_dimension(uint32_t value, uint32_t available,
                                uint32_t minimum) {
    if (available == 0) return 0;
    if (minimum > available) minimum = available;
    if (value < minimum) value = minimum;
    if (value > available) value = available;
    return value;
}

static void clamp_position(const edi_window_manager_t *manager,
                           edi_window_t *window) {
    uint32_t max_x = manager->screen_width > window->width
        ? manager->screen_width - window->width : 0;
    uint32_t max_y = manager->screen_height > window->height
        ? manager->screen_height - window->height : 0;
    if (window->x > max_x) window->x = max_x;
    if (window->y > max_y) window->y = max_y;
}

static void normalize_z_order(edi_window_manager_t *manager) {
    uint8_t assigned[EDI_WM_MAX_WINDOWS] = {0};
    uint32_t next = 1;
    for (size_t count = 0; count < EDI_WM_MAX_WINDOWS; ++count) {
        size_t lowest_index = EDI_WM_MAX_WINDOWS;
        uint32_t lowest_z = UINT32_MAX;
        for (size_t i = 0; i < EDI_WM_MAX_WINDOWS; ++i) {
            const edi_window_t *candidate = &manager->windows[i];
            if (!candidate->used || assigned[i]) continue;
            if (lowest_index == EDI_WM_MAX_WINDOWS ||
                candidate->z_order < lowest_z) {
                lowest_index = i;
                lowest_z = candidate->z_order;
            }
        }
        if (lowest_index == EDI_WM_MAX_WINDOWS) break;
        assigned[lowest_index] = 1;
        manager->windows[lowest_index].z_order = next++;
    }
    manager->next_z_order = next;
}

static void raise_window(edi_window_manager_t *manager, edi_window_t *window) {
    if (manager->next_z_order == UINT32_MAX)
        normalize_z_order(manager);
    window->z_order = manager->next_z_order++;
}

void edi_wm_init(edi_window_manager_t *manager,
                 uint32_t screen_width, uint32_t screen_height) {
    if (!manager) return;
    zero_memory(manager, sizeof(*manager));
    manager->screen_width = screen_width;
    manager->screen_height = screen_height;
    manager->next_id = 1;
    manager->next_z_order = 1;
}

int edi_wm_create(edi_window_manager_t *manager,
                  uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                  uint32_t *window_id) {
    if (!manager || !window_id || !manager->screen_width ||
        !manager->screen_height || !width || !height)
        return 0;
    edi_window_t *slot = NULL;
    for (size_t i = 0; i < EDI_WM_MAX_WINDOWS; ++i) {
        if (!manager->windows[i].used) {
            slot = &manager->windows[i];
            break;
        }
    }
    if (!slot || manager->next_id == 0 || manager->next_id == UINT32_MAX)
        return 0;

    zero_memory(slot, sizeof(*slot));
    slot->id = manager->next_id++;
    slot->width = clamp_dimension(width, manager->screen_width, EDI_WM_MIN_WIDTH);
    slot->height = clamp_dimension(height, manager->screen_height, EDI_WM_MIN_HEIGHT);
    slot->x = x;
    slot->y = y;
    slot->used = 1;
    slot->visible = 1;
    clamp_position(manager, slot);
    raise_window(manager, slot);
    *window_id = slot->id;
    return 1;
}

int edi_wm_destroy(edi_window_manager_t *manager, uint32_t window_id) {
    edi_window_t *window = find_window(manager, window_id);
    if (!window) return 0;
    zero_memory(window, sizeof(*window));
    return 1;
}

int edi_wm_focus(edi_window_manager_t *manager, uint32_t window_id) {
    edi_window_t *window = find_window(manager, window_id);
    if (!window || !window->visible || window->minimized) return 0;
    raise_window(manager, window);
    return 1;
}

int edi_wm_move(edi_window_manager_t *manager, uint32_t window_id,
                uint32_t x, uint32_t y) {
    edi_window_t *window = find_window(manager, window_id);
    if (!window || window->minimized || window->maximized) return 0;
    window->x = x;
    window->y = y;
    clamp_position(manager, window);
    return 1;
}

int edi_wm_resize(edi_window_manager_t *manager, uint32_t window_id,
                  uint32_t width, uint32_t height) {
    edi_window_t *window = find_window(manager, window_id);
    if (!manager || !window || window->minimized || window->maximized)
        return 0;
    uint32_t available_width = manager->screen_width > window->x
        ? manager->screen_width - window->x : 0;
    uint32_t available_height = manager->screen_height > window->y
        ? manager->screen_height - window->y : 0;
    if (!available_width || !available_height) return 0;
    window->width = clamp_dimension(width, available_width, EDI_WM_MIN_WIDTH);
    window->height = clamp_dimension(height, available_height, EDI_WM_MIN_HEIGHT);
    return 1;
}

int edi_wm_minimize(edi_window_manager_t *manager, uint32_t window_id) {
    edi_window_t *window = find_window(manager, window_id);
    if (!window) return 0;
    window->minimized = 1;
    window->visible = 0;
    return 1;
}

int edi_wm_maximize(edi_window_manager_t *manager, uint32_t window_id) {
    edi_window_t *window = find_window(manager, window_id);
    if (!manager || !window || window->minimized) return 0;
    if (!window->maximized) {
        window->restore_x = window->x;
        window->restore_y = window->y;
        window->restore_width = window->width;
        window->restore_height = window->height;
    }
    window->x = 0;
    window->y = 0;
    window->width = manager->screen_width;
    window->height = manager->screen_height;
    window->maximized = 1;
    raise_window(manager, window);
    return 1;
}

int edi_wm_restore(edi_window_manager_t *manager, uint32_t window_id) {
    edi_window_t *window = find_window(manager, window_id);
    if (!window) return 0;
    if (window->maximized) {
        window->x = window->restore_x;
        window->y = window->restore_y;
        window->width = window->restore_width;
        window->height = window->restore_height;
        window->maximized = 0;
        clamp_position(manager, window);
    }
    window->minimized = 0;
    window->visible = 1;
    raise_window(manager, window);
    return 1;
}

int32_t edi_wm_hit_test(const edi_window_manager_t *manager,
                        uint32_t x, uint32_t y) {
    if (!manager) return -1;
    const edi_window_t *top = NULL;
    for (size_t i = 0; i < EDI_WM_MAX_WINDOWS; ++i) {
        const edi_window_t *window = &manager->windows[i];
        if (!window->used || !window->visible || window->minimized ||
            x < window->x || y < window->y ||
            x - window->x >= window->width ||
            y - window->y >= window->height)
            continue;
        if (!top || window->z_order > top->z_order) top = window;
    }
    return top ? (int32_t)top->id : -1;
}

const edi_window_t *edi_wm_get(const edi_window_manager_t *manager,
                               uint32_t window_id) {
    return find_window_const(manager, window_id);
}
