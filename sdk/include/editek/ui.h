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

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    const char *label;
    uint32_t checked;
    uint32_t enabled;
    uint32_t mouse_down;
    uint32_t armed;
    uint32_t box_color;
    uint32_t check_color;
    uint32_t text_color;
} editek_ui_checkbox_t;

static inline void editek_ui_checkbox_init(editek_ui_checkbox_t *checkbox,
                                            uint32_t x, uint32_t y,
                                            uint32_t width,
                                            const char *label,
                                            uint32_t checked) {
    if (!checkbox) return;
    checkbox->x = x;
    checkbox->y = y;
    checkbox->width = width;
    checkbox->label = label;
    checkbox->checked = checked ? 1u : 0u;
    checkbox->enabled = 1u;
    checkbox->mouse_down = 0u;
    checkbox->armed = 0u;
    checkbox->box_color = 0x007C91A8u;
    checkbox->check_color = 0x00FFFFFFu;
    checkbox->text_color = 0x00E8EEF4u;
}

/* The hit target includes the 14-pixel box and the caller-sized label area. */
static inline int editek_ui_checkbox_contains(
    const editek_ui_checkbox_t *checkbox, int32_t x, int32_t y) {
    if (!checkbox || checkbox->width < 22u || x < 0 || y < 0 ||
        checkbox->x > UINT32_MAX - checkbox->width ||
        checkbox->y > UINT32_MAX - 16u)
        return 0;
    return (uint32_t)x >= checkbox->x &&
           (uint32_t)y >= checkbox->y &&
           (uint32_t)x - checkbox->x < checkbox->width &&
           (uint32_t)y - checkbox->y < 16u;
}

/* Returns 1 when the checkbox value changes, otherwise 0. */
static inline int editek_ui_checkbox_handle_event(
    editek_ui_checkbox_t *checkbox, const edi_window_event_t *event) {
    if (!checkbox || !event || event->type != EDI_WINDOW_EVENT_MOUSE)
        return 0;
    if (!checkbox->enabled) {
        checkbox->mouse_down = 0u;
        checkbox->armed = 0u;
        return 0;
    }

    int inside = editek_ui_checkbox_contains(checkbox, event->x, event->y);
    int left_down = (event->buttons & EDI_UI_MOUSE_LEFT_BUTTON) != 0;
    if (left_down) {
        if (!checkbox->mouse_down)
            checkbox->armed = inside ? 1u : 0u;
        checkbox->mouse_down = 1u;
        return 0;
    }

    int toggled = checkbox->mouse_down && checkbox->armed && inside;
    checkbox->mouse_down = 0u;
    checkbox->armed = 0u;
    if (toggled) checkbox->checked = checkbox->checked ? 0u : 1u;
    return toggled;
}

/* Draws into an existing window surface; the caller presents the window. */
static inline int editek_ui_checkbox_draw(
    int handle, const editek_ui_checkbox_t *checkbox) {
    if (handle <= 0 || !checkbox || !checkbox->label ||
        checkbox->width < 22u ||
        checkbox->x > UINT32_MAX - checkbox->width ||
        checkbox->x > UINT32_MAX - 22u ||
        checkbox->y > UINT32_MAX - 16u)
        return -1;

    uint32_t box_color = checkbox->enabled
        ? checkbox->box_color : 0x00434D57u;
    edi_window_rect_t box = {
        checkbox->x, checkbox->y, 14u, 14u, box_color
    };
    if (editek_window_fill_rect(handle, &box) < 0) return -1;

    if (checkbox->checked) {
        edi_window_rect_t mark_a = {
            checkbox->x + 3u, checkbox->y + 7u, 3u, 3u,
            checkbox->check_color
        };
        edi_window_rect_t mark_b = {
            checkbox->x + 6u, checkbox->y + 5u, 5u, 3u,
            checkbox->check_color
        };
        if (editek_window_fill_rect(handle, &mark_a) < 0 ||
            editek_window_fill_rect(handle, &mark_b) < 0)
            return -1;
    }

    uint32_t text_color = checkbox->enabled
        ? checkbox->text_color : 0x00818B95u;
    return editek_window_draw_text(handle, checkbox->x + 22u,
        checkbox->y + 3u, checkbox->label, text_color);
}


typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    char *buffer;
    uint32_t capacity;
    uint32_t length;
    uint32_t cursor;
    const char *placeholder;
    uint32_t focused;
    uint32_t enabled;
    uint32_t mouse_down;
    uint32_t armed;
    uint32_t background_color;
    uint32_t border_color;
    uint32_t text_color;
    uint32_t placeholder_color;
    uint32_t caret_color;
} editek_ui_text_input_t;

static inline uint32_t editek_ui_text_input_length(const char *text,
                                                   uint32_t capacity) {
    uint32_t length = 0u;
    if (!text || !capacity) return 0u;
    while (length < capacity && text[length]) ++length;
    return length;
}

static inline void editek_ui_text_input_init(
    editek_ui_text_input_t *input, uint32_t x, uint32_t y,
    uint32_t width, uint32_t height, char *buffer, uint32_t capacity,
    const char *placeholder) {
    if (!input) return;
    input->x = x;
    input->y = y;
    input->width = width;
    input->height = height;
    input->buffer = buffer;
    input->capacity = capacity;
    input->length = editek_ui_text_input_length(buffer, capacity);
    if (input->length == capacity && capacity) {
        input->length = capacity - 1u;
        buffer[input->length] = '\0';
    }
    input->cursor = input->length;
    input->placeholder = placeholder;
    input->focused = 0u;
    input->enabled = 1u;
    input->mouse_down = 0u;
    input->armed = 0u;
    input->background_color = 0x00111A27u;
    input->border_color = 0x006A8299u;
    input->text_color = 0x00F2F5F8u;
    input->placeholder_color = 0x00818B95u;
    input->caret_color = 0x00FFFFFFu;
}

static inline int editek_ui_text_input_valid(
    const editek_ui_text_input_t *input) {
    return input && input->buffer && input->capacity &&
        input->length < input->capacity &&
        input->cursor <= input->length &&
        input->buffer[input->length] == '\0' &&
        input->width >= 32u && input->height >= 22u &&
        input->x <= UINT32_MAX - input->width &&
        input->y <= UINT32_MAX - input->height;
}

static inline int editek_ui_text_input_contains(
    const editek_ui_text_input_t *input, int32_t x, int32_t y) {
    if (!input || x < 0 || y < 0 || !input->width || !input->height ||
        input->x > UINT32_MAX - input->width ||
        input->y > UINT32_MAX - input->height)
        return 0;
    return (uint32_t)x >= input->x && (uint32_t)y >= input->y &&
        (uint32_t)x - input->x < input->width &&
        (uint32_t)y - input->y < input->height;
}

static inline void editek_ui_text_input_insert(
    editek_ui_text_input_t *input, char value) {
    if (!editek_ui_text_input_valid(input) ||
        !input->enabled || input->length >= input->capacity - 1u)
        return;
    for (uint32_t i = input->length; i > input->cursor; --i)
        input->buffer[i] = input->buffer[i - 1u];
    input->buffer[input->cursor++] = value;
    ++input->length;
    input->buffer[input->length] = '\0';
}

/* Returns 1 when text or focus state changes, otherwise 0. */
static inline int editek_ui_text_input_handle_event(
    editek_ui_text_input_t *input, const edi_window_event_t *event) {
    if (!input || !event || !input->buffer || !input->capacity)
        return 0;
    if (!input->enabled) {
        int changed = input->focused || input->mouse_down || input->armed;
        input->focused = 0u;
        input->mouse_down = 0u;
        input->armed = 0u;
        return changed;
    }
    if (!editek_ui_text_input_valid(input)) return 0;

    if (event->type == EDI_WINDOW_EVENT_BLUR) {
        int changed = input->focused != 0u;
        input->focused = 0u;
        input->mouse_down = 0u;
        input->armed = 0u;
        return changed;
    }

    if (event->type == EDI_WINDOW_EVENT_MOUSE) {
        int inside = editek_ui_text_input_contains(input, event->x, event->y);
        int left_down = (event->buttons & EDI_UI_MOUSE_LEFT_BUTTON) != 0;
        if (left_down) {
            if (!input->mouse_down)
                input->armed = inside ? 1u : 0u;
            input->mouse_down = 1u;
            return 0;
        }
        int changed = input->focused !=
            (input->mouse_down && input->armed && inside);
        input->focused = input->mouse_down && input->armed && inside;
        input->mouse_down = 0u;
        input->armed = 0u;
        return changed;
    }

    if (!input->focused) return 0;
    if (event->type == EDI_WINDOW_EVENT_KEY &&
        event->buttons == EDI_KEY_STATE_DOWN) {
        switch (event->key) {
            case 0x4Bu: /* Left */
                if (!input->cursor) return 0;
                --input->cursor;
                return 1;
            case 0x4Du: /* Right */
                if (input->cursor >= input->length) return 0;
                ++input->cursor;
                return 1;
            case 0x47u: /* Home */
                if (!input->cursor) return 0;
                input->cursor = 0u;
                return 1;
            case 0x4Fu: /* End */
                if (input->cursor == input->length) return 0;
                input->cursor = input->length;
                return 1;
            case 0x53u: /* Delete */
                if (input->cursor < input->length) {
                    for (uint32_t i = input->cursor; i < input->length; ++i)
                        input->buffer[i] = input->buffer[i + 1u];
                    --input->length;
                    return 1;
                }
                return 0;
            default:
                return 0;
        }
    }

    if (event->type == EDI_WINDOW_EVENT_TEXT) {
        if (event->key == 8u) {
            if (!input->cursor) return 0;
            for (uint32_t i = input->cursor - 1u; i < input->length; ++i)
                input->buffer[i] = input->buffer[i + 1u];
            --input->cursor;
            --input->length;
            return 1;
        }
        if (event->key >= 32u && event->key <= 126u &&
            input->length < input->capacity - 1u) {
            editek_ui_text_input_insert(input, (char)event->key);
            return 1;
        }
    }
    return 0;
}

/* Draws a horizontally scrolling single-line field into an existing window. */
static inline int editek_ui_text_input_draw(
    int handle, const editek_ui_text_input_t *input) {
    if (handle <= 0 || !editek_ui_text_input_valid(input)) return -1;

    edi_window_rect_t border = {
        input->x, input->y, input->width, input->height,
        input->focused ? 0x004C8DCCu : input->border_color
    };
    edi_window_rect_t surface = {
        input->x + 1u, input->y + 1u,
        input->width - 2u, input->height - 2u,
        input->background_color
    };
    if (editek_window_fill_rect(handle, &border) < 0 ||
        editek_window_fill_rect(handle, &surface) < 0)
        return -1;

    uint32_t columns = (input->width - 18u) / 6u;
    if (columns > 103u) columns = 103u;
    uint32_t first = input->cursor > columns
        ? input->cursor - columns : 0u;
    char visible_text[104];
    uint32_t shown = input->length - first;
    if (shown > columns) shown = columns;
    if (shown > 103u) shown = 103u;
    int show_placeholder = !input->length && input->placeholder &&
                           !input->focused;
    const char *source = show_placeholder
        ? input->placeholder : input->buffer + first;
    uint32_t text_length = shown;
    if (show_placeholder) {
        text_length = editek_ui_text_input_length(source, columns);
    }
    for (uint32_t i = 0; i < text_length; ++i)
        visible_text[i] = source[i];
    visible_text[text_length] = '\0';
    uint32_t text_y = input->y + (input->height - 8u) / 2u;
    uint32_t color = show_placeholder
        ? input->placeholder_color : input->text_color;
    if (editek_window_draw_text(handle, input->x + 8u, text_y,
                                visible_text, color) < 0)
        return -1;

    if (input->focused) {
        uint32_t caret_column = input->cursor - first;
        edi_window_rect_t caret = {
            input->x + 8u + caret_column * 6u,
            input->y + (input->height - 10u) / 2u,
            2u, 10u, input->caret_color
        };
        if (editek_window_fill_rect(handle, &caret) < 0) return -1;
    }
    return 0;
}

#endif
