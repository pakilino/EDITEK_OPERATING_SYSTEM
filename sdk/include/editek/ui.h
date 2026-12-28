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
    uint32_t keyboard_down;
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
    button->keyboard_down = 0u;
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

/* Keyboard activation uses Set-1 Enter/Space make codes (0x1C/0x39). */
static inline int editek_ui_button_handle_key(
    editek_ui_button_t *button, const edi_window_event_t *event,
    int focused) {
    if (!button || !event) return 0;
    if (event->type == EDI_WINDOW_EVENT_BLUR) {
        button->keyboard_down = 0u;
        button->state = button->enabled
            ? EDI_UI_BUTTON_NORMAL : EDI_UI_BUTTON_DISABLED;
        return 0;
    }
    if (event->type != EDI_WINDOW_EVENT_KEY ||
        (event->key != 0x1Cu && event->key != 0x39u))
        return 0;
    if (event->buttons != EDI_KEY_STATE_DOWN) {
        int activated = button->keyboard_down && focused && button->enabled;
        button->keyboard_down = 0u;
        button->state = button->enabled
            ? EDI_UI_BUTTON_NORMAL : EDI_UI_BUTTON_DISABLED;
        return activated;
    }
    if (!focused || !button->enabled || button->keyboard_down) return 0;
    button->keyboard_down = 1u;
    button->state = EDI_UI_BUTTON_PRESSED;
    return 0;
}

/* Draws into an existing window surface; the caller presents the window. */
static inline int editek_ui_button_draw(int handle,
                                         const editek_ui_button_t *button) {
    if (handle <= 0 || !button || !button->label ||
        !button->width || !button->height ||
        button->x > UINT32_MAX - button->width ||
        button->y > UINT32_MAX - button->height ||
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
    uint32_t keyboard_down;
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
    checkbox->keyboard_down = 0u;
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

/* Space or Enter toggles a focused, enabled checkbox. */
static inline int editek_ui_checkbox_handle_key(
    editek_ui_checkbox_t *checkbox, const edi_window_event_t *event,
    int focused) {
    if (!checkbox || !event) return 0;
    if (event->type == EDI_WINDOW_EVENT_BLUR) {
        checkbox->keyboard_down = 0u;
        return 0;
    }
    if (event->type != EDI_WINDOW_EVENT_KEY ||
        (event->key != 0x1Cu && event->key != 0x39u))
        return 0;
    if (event->buttons != EDI_KEY_STATE_DOWN) {
        int activated = checkbox->keyboard_down && focused &&
                        checkbox->enabled;
        checkbox->keyboard_down = 0u;
        if (activated)
            checkbox->checked = checkbox->checked ? 0u : 1u;
        return activated;
    }
    if (!focused || !checkbox->enabled || checkbox->keyboard_down) return 0;
    checkbox->keyboard_down = 1u;
    return 0;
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


typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t item_height;
    const char *const *labels;
    uint32_t count;
    uint32_t selected;
    uint32_t enabled;
    uint32_t mouse_down;
    uint32_t armed_index;
    uint32_t radio_color;
    uint32_t selected_color;
    uint32_t text_color;
    uint32_t disabled_color;
} editek_ui_radio_group_t;

static inline void editek_ui_radio_group_init(
    editek_ui_radio_group_t *group, uint32_t x, uint32_t y,
    uint32_t width, uint32_t item_height, const char *const *labels,
    uint32_t count, uint32_t selected) {
    if (!group) return;
    group->x = x;
    group->y = y;
    group->width = width;
    group->item_height = item_height;
    group->labels = labels;
    group->count = count;
    group->selected = selected < count ? selected : 0u;
    group->enabled = 1u;
    group->mouse_down = 0u;
    group->armed_index = UINT32_MAX;
    group->radio_color = 0x007C91A8u;
    group->selected_color = 0x004C9BE8u;
    group->text_color = 0x00E8EEF4u;
    group->disabled_color = 0x00515B65u;
}

static inline int editek_ui_radio_group_valid(
    const editek_ui_radio_group_t *group) {
    if (!group || !group->labels || !group->count ||
        group->width < 18u || group->item_height < 16u ||
        group->selected >= group->count ||
        group->x > UINT32_MAX - group->width ||
        group->count > UINT32_MAX / group->item_height)
        return 0;
    uint32_t height = group->count * group->item_height;
    return group->y <= UINT32_MAX - height;
}

static inline int editek_ui_radio_group_contains(
    const editek_ui_radio_group_t *group, int32_t x, int32_t y,
    uint32_t *index_out) {
    if (!editek_ui_radio_group_valid(group) || x < 0 || y < 0 ||
        (uint32_t)x < group->x || (uint32_t)y < group->y ||
        (uint32_t)x - group->x >= group->width)
        return 0;
    uint32_t row = (uint32_t)y - group->y;
    if (row / group->item_height >= group->count) return 0;
    if (index_out) *index_out = row / group->item_height;
    return 1;
}

/* Returns 1 only when a click selects a different radio option. */
static inline int editek_ui_radio_group_handle_event(
    editek_ui_radio_group_t *group, const edi_window_event_t *event) {
    if (!group || !event) return 0;
    if (!group->enabled) {
        group->mouse_down = 0u;
        group->armed_index = UINT32_MAX;
        return 0;
    }
    if (!editek_ui_radio_group_valid(group) ||
        event->type != EDI_WINDOW_EVENT_MOUSE)
        return 0;

    uint32_t index = UINT32_MAX;
    int inside = editek_ui_radio_group_contains(
        group, event->x, event->y, &index);
    int left_down = (event->buttons & EDI_UI_MOUSE_LEFT_BUTTON) != 0;
    if (left_down) {
        if (!group->mouse_down)
            group->armed_index = inside ? index : UINT32_MAX;
        group->mouse_down = 1u;
        return 0;
    }

    int selected = group->mouse_down &&
        group->armed_index < group->count && inside &&
        index == group->armed_index;
    group->mouse_down = 0u;
    group->armed_index = UINT32_MAX;
    if (selected && group->selected != index) {
        group->selected = index;
        return 1;
    }
    return 0;
}

/* Arrow keys wrap; Home/End select the first/last radio option. */
static inline int editek_ui_radio_group_handle_key(
    editek_ui_radio_group_t *group, const edi_window_event_t *event,
    int focused) {
    if (!group || !event || !focused || !group->enabled ||
        !editek_ui_radio_group_valid(group) ||
        event->type != EDI_WINDOW_EVENT_KEY ||
        event->buttons != EDI_KEY_STATE_DOWN)
        return 0;
    if (event->key == 0x47u) {
        int changed = group->selected != 0u;
        group->selected = 0u;
        return changed;
    }
    if (event->key == 0x4Fu) {
        uint32_t last = group->count - 1u;
        int changed = group->selected != last;
        group->selected = last;
        return changed;
    }
    int reverse = event->key == 0x48u || event->key == 0x4Bu;
    int forward = event->key == 0x50u || event->key == 0x4Du;
    if (!reverse && !forward) return 0;
    uint32_t next = reverse
        ? (group->selected ? group->selected - 1u : group->count - 1u)
        : (group->selected + 1u == group->count ? 0u : group->selected + 1u);
    if (next == group->selected) return 0;
    group->selected = next;
    return 1;
}

/* Draws circular radio indicators and labels into an existing window. */
static inline int editek_ui_radio_group_draw(
    int handle, const editek_ui_radio_group_t *group) {
    if (handle <= 0 || !editek_ui_radio_group_valid(group)) return -1;
    for (uint32_t i = 0; i < group->count; ++i) {
        if (!group->labels[i]) return -1;
        uint32_t top = group->y + i * group->item_height +
            (group->item_height - 8u) / 2u;
        uint32_t ring = group->enabled
            ? group->radio_color : group->disabled_color;
        uint32_t dot = group->enabled
            ? group->selected_color : group->disabled_color;
        edi_window_rect_t parts[5] = {
            {group->x + 2u, top, 4u, 1u, ring},
            {group->x + 1u, top + 1u, 6u, 1u, ring},
            {group->x, top + 2u, 8u, 4u, ring},
            {group->x + 1u, top + 6u, 6u, 1u, ring},
            {group->x + 2u, top + 7u, 4u, 1u, ring}
        };
        for (uint32_t part = 0; part < 5u; ++part)
            if (editek_window_fill_rect(handle, &parts[part]) < 0)
                return -1;
        if (group->selected == i) {
            edi_window_rect_t mark = {
                group->x + 2u, top + 2u, 4u, 4u, dot
            };
            if (editek_window_fill_rect(handle, &mark) < 0) return -1;
        }
        if (editek_window_draw_text(handle, group->x + 12u,
                group->y + i * group->item_height +
                    (group->item_height - 8u) / 2u,
                group->labels[i], group->enabled
                    ? group->text_color : group->disabled_color) < 0)
            return -1;
    }
    return 0;
}


typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t minimum;
    uint32_t maximum;
    uint32_t value;
    uint32_t enabled;
    uint32_t dragging;
    uint32_t track_color;
    uint32_t fill_color;
    uint32_t thumb_color;
    uint32_t disabled_color;
} editek_ui_slider_t;

static inline void editek_ui_slider_init(
    editek_ui_slider_t *slider, uint32_t x, uint32_t y,
    uint32_t width, uint32_t height, uint32_t minimum,
    uint32_t maximum, uint32_t value) {
    if (!slider) return;
    slider->x = x;
    slider->y = y;
    slider->width = width;
    slider->height = height;
    slider->minimum = minimum;
    slider->maximum = maximum;
    slider->value = value < minimum ? minimum :
        (value > maximum ? maximum : value);
    slider->enabled = 1u;
    slider->dragging = 0u;
    slider->track_color = 0x00434D57u;
    slider->fill_color = 0x004C9BE8u;
    slider->thumb_color = 0x00E8EEF4u;
    slider->disabled_color = 0x00515B65u;
}

static inline int editek_ui_slider_valid(const editek_ui_slider_t *slider) {
    return slider && slider->maximum > slider->minimum &&
        slider->width >= 16u && slider->height >= 12u &&
        slider->x <= UINT32_MAX - slider->width &&
        slider->y <= UINT32_MAX - slider->height &&
        slider->value >= slider->minimum &&
        slider->value <= slider->maximum;
}

static inline int editek_ui_slider_contains(
    const editek_ui_slider_t *slider, int32_t x, int32_t y) {
    if (!editek_ui_slider_valid(slider) || x < 0 || y < 0)
        return 0;
    return (uint32_t)x >= slider->x && (uint32_t)y >= slider->y &&
        (uint32_t)x - slider->x < slider->width &&
        (uint32_t)y - slider->y < slider->height;
}

static inline uint32_t editek_ui_slider_value_at(
    const editek_ui_slider_t *slider, int32_t x) {
    if (!editek_ui_slider_valid(slider) || slider->width <= 1u)
        return slider ? slider->minimum : 0u;
    uint32_t position;
    if (x < 0 || (uint32_t)x <= slider->x) position = 0u;
    else if ((uint32_t)x - slider->x >= slider->width - 1u)
        position = slider->width - 1u;
    else position = (uint32_t)x - slider->x;
    uint64_t range = (uint64_t)slider->maximum - slider->minimum;
    uint64_t offset = ((uint64_t)position * range) /
        (slider->width - 1u);
    return slider->minimum + (uint32_t)offset;
}

/* Returns 1 when the slider value changes, otherwise 0. */
static inline int editek_ui_slider_handle_event(
    editek_ui_slider_t *slider, const edi_window_event_t *event) {
    if (!slider || !event) return 0;
    if (!slider->enabled) {
        slider->dragging = 0u;
        return 0;
    }
    if (!editek_ui_slider_valid(slider) ||
        event->type != EDI_WINDOW_EVENT_MOUSE)
        return 0;

    int left_down = (event->buttons & EDI_UI_MOUSE_LEFT_BUTTON) != 0;
    int inside = editek_ui_slider_contains(slider, event->x, event->y);
    if (left_down) {
        if (!slider->dragging && !inside) return 0;
        slider->dragging = 1u;
    } else if (!slider->dragging) {
        return 0;
    }

    uint32_t next = editek_ui_slider_value_at(slider, event->x);
    int changed = next != slider->value;
    slider->value = next;
    if (!left_down) slider->dragging = 0u;
    return changed;
}

/* Arrow keys adjust by one; Home/End jump to the minimum/maximum. */
static inline int editek_ui_slider_handle_key(
    editek_ui_slider_t *slider, const edi_window_event_t *event,
    int focused) {
    if (!slider || !event || !focused || !slider->enabled ||
        !editek_ui_slider_valid(slider) ||
        event->type != EDI_WINDOW_EVENT_KEY ||
        event->buttons != EDI_KEY_STATE_DOWN)
        return 0;
    if (event->key == 0x47u) {
        int changed = slider->value != slider->minimum;
        slider->value = slider->minimum;
        return changed;
    }
    if (event->key == 0x4Fu) {
        int changed = slider->value != slider->maximum;
        slider->value = slider->maximum;
        return changed;
    }
    int decrease = event->key == 0x4Bu || event->key == 0x50u;
    int increase = event->key == 0x4Du || event->key == 0x48u;
    if (decrease) {
        if (slider->value == slider->minimum) return 0;
        --slider->value;
        return 1;
    }
    if (increase) {
        if (slider->value == slider->maximum) return 0;
        ++slider->value;
        return 1;
    }
    return 0;
}

/* Draws a track, filled range, and draggable thumb into an existing window. */
static inline int editek_ui_slider_draw(
    int handle, const editek_ui_slider_t *slider) {
    if (handle <= 0 || !editek_ui_slider_valid(slider)) return -1;
    uint64_t range = (uint64_t)slider->maximum - slider->minimum;
    uint64_t offset = (uint64_t)slider->value - slider->minimum;
    uint32_t position = (uint32_t)(
        offset * (slider->width - 1u) / range);
    uint32_t track_y = slider->y + slider->height / 2u - 2u;
    uint32_t track_color = slider->enabled
        ? slider->track_color : slider->disabled_color;
    uint32_t fill_color = slider->enabled
        ? slider->fill_color : slider->disabled_color;
    uint32_t thumb_color = slider->enabled
        ? slider->thumb_color : slider->disabled_color;

    edi_window_rect_t track = {
        slider->x, track_y, slider->width, 4u, track_color
    };
    edi_window_rect_t fill = {
        slider->x, track_y, position + 1u, 4u, fill_color
    };
    if (editek_window_fill_rect(handle, &track) < 0 ||
        editek_window_fill_rect(handle, &fill) < 0)
        return -1;

    uint32_t thumb_x = slider->x + position;
    if (thumb_x < slider->x + 4u) thumb_x = slider->x;
    else thumb_x -= 4u;
    if (thumb_x > slider->x + slider->width - 8u)
        thumb_x = slider->x + slider->width - 8u;
    edi_window_rect_t thumb = {
        thumb_x, slider->y, 8u, slider->height, thumb_color
    };
    return editek_window_fill_rect(handle, &thumb);
}


/*
 * Lightweight keyboard focus traversal for caller-owned controls.
 * enabled[] contains one byte per control; nonzero entries participate.
 * focused is UINT32_MAX when no control currently owns focus.
 */
typedef struct {
    const uint8_t *enabled;
    uint32_t count;
    uint32_t focused;
} editek_ui_focus_group_t;

static inline void editek_ui_focus_group_init(
    editek_ui_focus_group_t *group, const uint8_t *enabled,
    uint32_t count, uint32_t focused) {
    if (!group) return;
    group->enabled = enabled;
    group->count = count;
    group->focused = UINT32_MAX;
    if (!enabled || !count) return;
    if (focused < count && enabled[focused]) group->focused = focused;
}

/* Sets focus to an enabled control, for example after a mouse click. */
static inline int editek_ui_focus_group_set(
    editek_ui_focus_group_t *group, uint32_t index) {
    if (!group || !group->enabled || index >= group->count ||
        !group->enabled[index])
        return 0;
    int changed = group->focused != index;
    group->focused = index;
    return changed;
}

/* Clears focus when a click or application action leaves the control group. */
static inline int editek_ui_focus_group_clear(
    editek_ui_focus_group_t *group) {
    if (!group) return 0;
    int changed = group->focused != UINT32_MAX;
    group->focused = UINT32_MAX;
    return changed;
}

/* Advances to the next enabled control; reverse implements Shift+Tab. */
static inline int editek_ui_focus_group_advance(
    editek_ui_focus_group_t *group, int reverse) {
    if (!group || !group->enabled || !group->count) return 0;
    uint32_t start = group->focused;
    for (uint32_t step = 0u; step < group->count; ++step) {
        uint32_t index;
        if (start >= group->count) {
            index = reverse ? group->count - 1u - step : step;
        } else {
            uint32_t offset = step + 1u;
            if (reverse) {
                index = start >= offset
                    ? start - offset
                    : group->count - (offset - start);
            } else {
                index = offset >= group->count - start
                    ? offset - (group->count - start)
                    : start + offset;
            }
        }
        if (group->enabled[index]) {
            int changed = group->focused != index;
            group->focused = index;
            return changed;
        }
    }
    group->focused = UINT32_MAX;
    return start != UINT32_MAX;
}

/* Handles Tab key-down; reverse is supplied by the app's Shift-key state. */
static inline int editek_ui_focus_group_handle_key(
    editek_ui_focus_group_t *group, const edi_window_event_t *event,
    int reverse) {
    if (!group || !event || event->type != EDI_WINDOW_EVENT_KEY ||
        event->key != 0x0Fu || event->buttons != EDI_KEY_STATE_DOWN)
        return 0;
    return editek_ui_focus_group_advance(group, reverse);
}

#endif
