#ifndef EDITEK_USER_UI_H
#define EDITEK_USER_UI_H

#include <stdint.h>
#include "editek/syscall.h"

#define EDI_UI_MOUSE_LEFT_BUTTON 1u

#define EDI_UI_BUTTON_NORMAL 0u
#define EDI_UI_BUTTON_HOVER 1u
#define EDI_UI_BUTTON_PRESSED 2u
#define EDI_UI_BUTTON_DISABLED 3u

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    const char *label;
    uint32_t normal_color;
    uint32_t hover_color;
    uint32_t pressed_color;
    uint32_t disabled_color;
    uint32_t text_color;
    uint32_t state;
    uint32_t enabled;
    uint32_t mouse_down;
    uint32_t armed;
} editek_ui_button_t;

static inline void editek_ui_button_init(editek_ui_button_t *button,
                                          uint32_t x, uint32_t y,
                                          uint32_t width, uint32_t height,
                                          const char *label) {
    if (!button) return;
    button->x = x;
    button->y = y;
    button->width = width;
    button->height = height;
    button->label = label;
    button->normal_color = 0x003A5878u;
    button->hover_color = 0x004C7298u;
    button->pressed_color = 0x00283F59u;
    button->disabled_color = 0x00333333u;
    button->text_color = 0x00FFFFFFu;
    button->state = EDI_UI_BUTTON_NORMAL;
    button->enabled = 1u;
    button->mouse_down = 0u;
    button->armed = 0u;
}

static inline int editek_ui_button_contains(const editek_ui_button_t *button,
                                             int32_t x, int32_t y) {
    if (!button || !button->width || !button->height || x < 0 || y < 0)
        return 0;
    return (uint32_t)x >= button->x && (uint32_t)y >= button->y &&
           (uint32_t)x - button->x < button->width &&
           (uint32_t)y - button->y < button->height;
}

/*
 * Returns 1 only when a left-button press begins and ends inside the button.
 * Mouse coordinates are window-local, matching EDI_WINDOW_EVENT_MOUSE.
 */
static inline int editek_ui_button_handle_event(
    editek_ui_button_t *button, const edi_window_event_t *event) {
    if (!button || !event || event->type != EDI_WINDOW_EVENT_MOUSE)
        return 0;
    if (!button->enabled) {
        button->state = EDI_UI_BUTTON_DISABLED;
        button->mouse_down = 0u;
        button->armed = 0u;
        return 0;
    }

    int inside = editek_ui_button_contains(button, event->x, event->y);
    int left_down = (event->buttons & EDI_UI_MOUSE_LEFT_BUTTON) != 0;
    if (left_down) {
        if (!button->mouse_down)
            button->armed = inside ? 1u : 0u;
        button->mouse_down = 1u;
        button->state = button->armed && inside
            ? EDI_UI_BUTTON_PRESSED : EDI_UI_BUTTON_NORMAL;
        return 0;
    }

    int clicked = button->mouse_down && button->armed && inside;
    button->mouse_down = 0u;
    button->armed = 0u;
    button->state = inside ? EDI_UI_BUTTON_HOVER : EDI_UI_BUTTON_NORMAL;
    return clicked;
}

/* Draws into an existing window surface; the caller presents the window. */
static inline int editek_ui_button_draw(int handle,
                                         const editek_ui_button_t *button) {
    if (handle <= 0 || !button || !button->label ||
        !button->width || !button->height ||
        button->x > UINT32_MAX - 8u)
        return -1;

    uint32_t color = button->normal_color;
    if (!button->enabled || button->state == EDI_UI_BUTTON_DISABLED)
        color = button->disabled_color;
    else if (button->state == EDI_UI_BUTTON_PRESSED)
        color = button->pressed_color;
    else if (button->state == EDI_UI_BUTTON_HOVER)
        color = button->hover_color;

    edi_window_rect_t rect = {
        button->x, button->y, button->width, button->height, color
    };
    if (editek_window_fill_rect(handle, &rect) < 0) return -1;

    uint32_t text_y = button->y +
        (button->height > 8u ? (button->height - 8u) / 2u : 0u);
    return editek_window_draw_text(handle, button->x + 8u, text_y,
                                   button->label, button->text_color);
}

#endif
