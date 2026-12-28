#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "editek/ui.h"

static edi_window_event_t mouse_event(int32_t x, int32_t y,
                                      uint32_t buttons) {
    edi_window_event_t event = {
        EDI_WINDOW_EVENT_MOUSE, x, y, 0u, buttons
    };
    return event;
}

static void test_button(void) {
    editek_ui_button_t button;
    editek_ui_button_init(&button, 10u, 20u, 100u, 30u, "Launch");

    assert(button.state == EDI_UI_BUTTON_NORMAL);
    assert(button.enabled == 1u);
    assert(editek_ui_button_contains(&button, 10, 20));
    assert(editek_ui_button_contains(&button, 109, 49));
    assert(!editek_ui_button_contains(&button, 110, 20));
    assert(!editek_ui_button_contains(&button, 10, 50));
    assert(!editek_ui_button_contains(&button, -1, 25));
    assert(!editek_ui_button_contains(&button, 20, -1));

    edi_window_event_t key = {EDI_WINDOW_EVENT_KEY, 20, 25, 0x1Eu, 1u};
    assert(!editek_ui_button_handle_event(&button, &key));
    assert(button.state == EDI_UI_BUTTON_NORMAL);

    edi_window_event_t activate = {
        EDI_WINDOW_EVENT_KEY, 0, 0, 0x39u, EDI_KEY_STATE_DOWN
    };
    assert(!editek_ui_button_handle_key(&button, &activate, 0));
    assert(!editek_ui_button_handle_key(&button, &activate, 1));
    assert(button.state == EDI_UI_BUTTON_PRESSED);
    assert(!editek_ui_button_handle_key(&button, &activate, 1));
    activate.buttons = EDI_KEY_STATE_UP;
    assert(editek_ui_button_handle_key(&button, &activate, 1));
    assert(button.state == EDI_UI_BUTTON_NORMAL);
    activate.buttons = EDI_KEY_STATE_DOWN;
    assert(!editek_ui_button_handle_key(&button, &activate, 1));
    edi_window_event_t blur = {EDI_WINDOW_EVENT_BLUR, 0, 0, 0u, 0u};
    assert(!editek_ui_button_handle_key(&button, &blur, 0));
    activate.buttons = EDI_KEY_STATE_UP;
    assert(!editek_ui_button_handle_key(&button, &activate, 0));
    activate.buttons = EDI_KEY_STATE_DOWN;
    button.enabled = 0u;
    assert(!editek_ui_button_handle_key(&button, &activate, 1));
    button.enabled = 1u;

    edi_window_event_t down = mouse_event(20, 25, EDI_UI_MOUSE_LEFT_BUTTON);
    edi_window_event_t held = mouse_event(30, 30, EDI_UI_MOUSE_LEFT_BUTTON);
    edi_window_event_t up = mouse_event(30, 30, 0u);
    assert(!editek_ui_button_handle_event(&button, &down));
    assert(button.state == EDI_UI_BUTTON_PRESSED);
    assert(!editek_ui_button_handle_event(&button, &held));
    assert(button.state == EDI_UI_BUTTON_PRESSED);
    assert(editek_ui_button_handle_event(&button, &up));
    assert(button.state == EDI_UI_BUTTON_HOVER);

    down = mouse_event(20, 25, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(120, 25, 0u);
    assert(!editek_ui_button_handle_event(&button, &down));
    assert(!editek_ui_button_handle_event(&button, &up));
    assert(button.state == EDI_UI_BUTTON_NORMAL);

    down = mouse_event(120, 25, EDI_UI_MOUSE_LEFT_BUTTON);
    held = mouse_event(20, 25, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(20, 25, 0u);
    assert(!editek_ui_button_handle_event(&button, &down));
    assert(!editek_ui_button_handle_event(&button, &held));
    assert(button.state == EDI_UI_BUTTON_NORMAL);
    assert(!editek_ui_button_handle_event(&button, &up));

    button.enabled = 0u;
    down = mouse_event(20, 25, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(20, 25, 0u);
    assert(!editek_ui_button_handle_event(&button, &down));
    assert(button.state == EDI_UI_BUTTON_DISABLED);
    assert(!editek_ui_button_handle_event(&button, &up));
    assert(button.mouse_down == 0u);
    assert(button.armed == 0u);

    editek_ui_button_init(&button, 0u, 0u, 0u, 20u, "Invalid");
    assert(!editek_ui_button_contains(&button, 0, 0));
    assert(editek_ui_button_draw(1, &button) == -1);
    assert(editek_ui_button_draw(0, &button) == -1);

    editek_ui_button_init(&button, UINT32_MAX - 5u, 0u,
                          10u, 20u, "Overflow X");
    assert(editek_ui_button_draw(1, &button) == -1);
    editek_ui_button_init(&button, 0u, UINT32_MAX - 5u,
                          20u, 10u, "Overflow Y");
    assert(editek_ui_button_draw(1, &button) == -1);
}

static void test_checkbox(void) {
    editek_ui_checkbox_t checkbox;
    editek_ui_checkbox_init(&checkbox, 12u, 18u, 140u,
                            "Enable notifications", 0u);
    assert(!checkbox.checked);
    assert(checkbox.enabled);
    assert(editek_ui_checkbox_contains(&checkbox, 12, 18));
    assert(editek_ui_checkbox_contains(&checkbox, 151, 33));
    assert(!editek_ui_checkbox_contains(&checkbox, 152, 18));
    assert(!editek_ui_checkbox_contains(&checkbox, 12, 34));
    assert(!editek_ui_checkbox_contains(&checkbox, -1, 20));
    assert(!editek_ui_checkbox_contains(&checkbox, 20, -1));

    edi_window_event_t key = {EDI_WINDOW_EVENT_KEY, 20, 20, 0x1Eu, 1u};
    assert(!editek_ui_checkbox_handle_event(&checkbox, &key));
    assert(!checkbox.checked);

    edi_window_event_t activate = {
        EDI_WINDOW_EVENT_KEY, 0, 0, 0x1Cu, EDI_KEY_STATE_DOWN
    };
    assert(!editek_ui_checkbox_handle_key(&checkbox, &activate, 0));
    assert(!editek_ui_checkbox_handle_key(&checkbox, &activate, 1));
    assert(!checkbox.checked);
    assert(!editek_ui_checkbox_handle_key(&checkbox, &activate, 1));
    activate.buttons = EDI_KEY_STATE_UP;
    assert(editek_ui_checkbox_handle_key(&checkbox, &activate, 1));
    assert(checkbox.checked);
    activate.buttons = EDI_KEY_STATE_DOWN;
    assert(!editek_ui_checkbox_handle_key(&checkbox, &activate, 1));
    edi_window_event_t blur = {EDI_WINDOW_EVENT_BLUR, 0, 0, 0u, 0u};
    assert(!editek_ui_checkbox_handle_key(&checkbox, &blur, 0));
    activate.buttons = EDI_KEY_STATE_UP;
    assert(!editek_ui_checkbox_handle_key(&checkbox, &activate, 0));
    assert(checkbox.checked);
    activate.buttons = EDI_KEY_STATE_DOWN;
    checkbox.checked = 0u;

    edi_window_event_t down = mouse_event(20, 24, EDI_UI_MOUSE_LEFT_BUTTON);
    edi_window_event_t up = mouse_event(20, 24, 0u);
    assert(!editek_ui_checkbox_handle_event(&checkbox, &down));
    assert(!checkbox.checked);
    assert(editek_ui_checkbox_handle_event(&checkbox, &up));
    assert(checkbox.checked);

    down = mouse_event(20, 24, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(200, 24, 0u);
    assert(!editek_ui_checkbox_handle_event(&checkbox, &down));
    assert(!editek_ui_checkbox_handle_event(&checkbox, &up));
    assert(checkbox.checked);

    down = mouse_event(200, 24, EDI_UI_MOUSE_LEFT_BUTTON);
    edi_window_event_t held = mouse_event(20, 24, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(20, 24, 0u);
    assert(!editek_ui_checkbox_handle_event(&checkbox, &down));
    assert(!editek_ui_checkbox_handle_event(&checkbox, &held));
    assert(!editek_ui_checkbox_handle_event(&checkbox, &up));
    assert(checkbox.checked);

    checkbox.enabled = 0u;
    down = mouse_event(20, 24, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(20, 24, 0u);
    assert(!editek_ui_checkbox_handle_event(&checkbox, &down));
    assert(!editek_ui_checkbox_handle_event(&checkbox, &up));
    assert(checkbox.checked);
    assert(!checkbox.mouse_down);
    assert(!checkbox.armed);

    editek_ui_checkbox_init(&checkbox, 0u, 0u, 21u, "Bad", 0u);
    assert(!editek_ui_checkbox_contains(&checkbox, 0, 0));
    assert(editek_ui_checkbox_draw(1, &checkbox) == -1);
    assert(editek_ui_checkbox_draw(0, &checkbox) == -1);

    editek_ui_checkbox_init(&checkbox, UINT32_MAX - 10u, 0u,
                            22u, "Overflow", 0u);
    assert(!editek_ui_checkbox_contains(&checkbox, -1, 0));
    assert(editek_ui_checkbox_draw(1, &checkbox) == -1);
}


static edi_window_event_t text_event(uint32_t value) {
    edi_window_event_t event = {
        EDI_WINDOW_EVENT_TEXT, 0, 0, value, 0u
    };
    return event;
}

static edi_window_event_t key_event(uint32_t key) {
    edi_window_event_t event = {
        EDI_WINDOW_EVENT_KEY, 0, 0, key, EDI_KEY_STATE_DOWN
    };
    return event;
}

static int send_text(editek_ui_text_input_t *input, uint32_t value) {
    edi_window_event_t event = text_event(value);
    return editek_ui_text_input_handle_event(input, &event);
}

static void test_text_input(void) {
    char buffer[8] = {0};
    editek_ui_text_input_t input;
    editek_ui_text_input_init(&input, 10u, 12u, 120u, 28u,
                              buffer, sizeof(buffer), "Type here");
    assert(input.length == 0u);
    assert(input.cursor == 0u);
    assert(input.enabled);
    assert(!input.focused);
    assert(editek_ui_text_input_contains(&input, 10, 12));
    assert(editek_ui_text_input_contains(&input, 129, 39));
    assert(!editek_ui_text_input_contains(&input, 130, 12));
    assert(!editek_ui_text_input_contains(&input, 10, 40));
    assert(!editek_ui_text_input_contains(&input, -1, 20));
    assert(!editek_ui_text_input_contains(&input, 20, -1));

    edi_window_event_t down = mouse_event(20, 20, EDI_UI_MOUSE_LEFT_BUTTON);
    edi_window_event_t up = mouse_event(20, 20, 0u);
    assert(!editek_ui_text_input_handle_event(&input, &down));
    assert(editek_ui_text_input_handle_event(&input, &up));
    assert(input.focused);

    assert(send_text(&input, 'c'));
    assert(send_text(&input, 'a'));
    assert(send_text(&input, 't'));
    assert(strcmp(buffer, "cat") == 0);
    assert(input.length == 3u && input.cursor == 3u);

    edi_window_event_t key = key_event(0x4Bu);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(input.cursor == 2u);
    assert(send_text(&input, 'r'));
    assert(strcmp(buffer, "cart") == 0);

    key = key_event(0x53u);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(strcmp(buffer, "car") == 0);

    key = key_event(0x47u);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(input.cursor == 0u);
    assert(!send_text(&input, 8u));
    key = key_event(0x4Du);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(send_text(&input, 8u));
    assert(strcmp(buffer, "ar") == 0);

    key = key_event(0x4Fu);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(input.cursor == input.length);

    assert(send_text(&input, '1'));
    assert(send_text(&input, '2'));
    assert(send_text(&input, '3'));
    assert(send_text(&input, '4'));
    assert(send_text(&input, '5'));
    assert(strcmp(buffer, "ar12345") == 0);
    assert(input.length == sizeof(buffer) - 1u);
    assert(!send_text(&input, '6'));
    assert(input.buffer[input.length] == '\0');

    edi_window_event_t blur = {EDI_WINDOW_EVENT_BLUR, 0, 0, 0u, 0u};
    assert(editek_ui_text_input_handle_event(&input, &blur));
    assert(!input.focused);
    assert(!send_text(&input, 'x'));

    down = mouse_event(200, 200, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(200, 200, 0u);
    assert(!editek_ui_text_input_handle_event(&input, &down));
    assert(!editek_ui_text_input_handle_event(&input, &up));
    assert(!input.focused);

    input.enabled = 0u;
    input.focused = 1u;
    assert(send_text(&input, 'x'));
    assert(!input.focused);
    assert(strcmp(buffer, "ar12345") == 0);

    char full[3] = {'a', 'b', 'c'};
    editek_ui_text_input_init(&input, 0u, 0u, 80u, 24u,
                              full, sizeof(full), 0);
    assert(strcmp(full, "ab") == 0);
    assert(input.length == 2u);

    editek_ui_text_input_init(&input, UINT32_MAX - 10u, 0u,
                              32u, 24u, buffer, sizeof(buffer), 0);
    assert(!editek_ui_text_input_valid(&input));
    assert(editek_ui_text_input_draw(1, &input) == -1);
    assert(editek_ui_text_input_draw(0, &input) == -1);

    editek_ui_text_input_init(&input, 0u, UINT32_MAX - 10u,
                              32u, 24u, buffer, sizeof(buffer), 0);
    assert(!editek_ui_text_input_valid(&input));
}


static void test_radio_group(void) {
    const char *labels[] = {"Automatic", "Light", "Dark"};
    editek_ui_radio_group_t group;
    editek_ui_radio_group_init(&group, 15u, 20u, 140u, 20u,
                               labels, 3u, 0u);
    assert(editek_ui_radio_group_valid(&group));
    assert(group.selected == 0u);
    uint32_t index = UINT32_MAX;
    assert(editek_ui_radio_group_contains(&group, 15, 20, &index));
    assert(index == 0u);
    assert(editek_ui_radio_group_contains(&group, 154, 79, &index));
    assert(index == 2u);
    assert(!editek_ui_radio_group_contains(&group, 155, 20, &index));
    assert(!editek_ui_radio_group_contains(&group, 15, 80, &index));
    assert(!editek_ui_radio_group_contains(&group, -1, 25, &index));
    assert(!editek_ui_radio_group_contains(&group, 20, -1, &index));

    edi_window_event_t key = {
        EDI_WINDOW_EVENT_KEY, 0, 0, 0x50u, EDI_KEY_STATE_DOWN
    };
    assert(!editek_ui_radio_group_handle_key(&group, &key, 0));
    assert(editek_ui_radio_group_handle_key(&group, &key, 1));
    assert(group.selected == 1u);
    assert(editek_ui_radio_group_handle_key(&group, &key, 1));
    assert(group.selected == 2u);
    assert(editek_ui_radio_group_handle_key(&group, &key, 1));
    assert(group.selected == 0u);
    key.key = 0x4Fu;
    assert(editek_ui_radio_group_handle_key(&group, &key, 1));
    assert(group.selected == 2u);
    assert(!editek_ui_radio_group_handle_key(&group, &key, 1));
    key.key = 0x47u;
    assert(editek_ui_radio_group_handle_key(&group, &key, 1));
    assert(group.selected == 0u);
    assert(!editek_ui_radio_group_handle_key(&group, &key, 1));
    key.key = 0x48u;
    assert(editek_ui_radio_group_handle_key(&group, &key, 1));
    assert(group.selected == 2u);
    assert(editek_ui_radio_group_handle_key(&group, &key, 1));
    assert(group.selected == 1u);
    group.enabled = 0u;
    assert(!editek_ui_radio_group_handle_key(&group, &key, 1));
    key.key = 0x47u;
    assert(!editek_ui_radio_group_handle_key(&group, &key, 1));
    key.key = 0x4Fu;
    assert(!editek_ui_radio_group_handle_key(&group, &key, 1));
    group.enabled = 1u;
    assert(!editek_ui_radio_group_handle_key(&group, &key, 0));
    group.selected = 0u;

    edi_window_event_t down = mouse_event(20, 45, EDI_UI_MOUSE_LEFT_BUTTON);
    edi_window_event_t up = mouse_event(20, 45, 0u);
    assert(!editek_ui_radio_group_handle_event(&group, &down));
    assert(editek_ui_radio_group_handle_event(&group, &up));
    assert(group.selected == 1u);

    down = mouse_event(20, 45, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(20, 45, 0u);
    assert(!editek_ui_radio_group_handle_event(&group, &down));
    assert(!editek_ui_radio_group_handle_event(&group, &up));
    assert(group.selected == 1u);

    down = mouse_event(20, 65, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(20, 45, 0u);
    assert(!editek_ui_radio_group_handle_event(&group, &down));
    assert(!editek_ui_radio_group_handle_event(&group, &up));
    assert(group.selected == 1u);

    down = mouse_event(200, 200, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(20, 65, 0u);
    assert(!editek_ui_radio_group_handle_event(&group, &down));
    assert(!editek_ui_radio_group_handle_event(&group, &up));
    assert(group.selected == 1u);

    group.enabled = 0u;
    down = mouse_event(20, 65, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(20, 65, 0u);
    assert(!editek_ui_radio_group_handle_event(&group, &down));
    assert(!editek_ui_radio_group_handle_event(&group, &up));
    assert(group.selected == 1u);
    assert(!group.mouse_down);
    assert(group.armed_index == UINT32_MAX);

    editek_ui_radio_group_init(&group, 0u, 0u, 17u, 20u,
                               labels, 3u, 0u);
    assert(!editek_ui_radio_group_valid(&group));
    assert(!editek_ui_radio_group_contains(&group, 0, 0, &index));
    assert(editek_ui_radio_group_draw(1, &group) == -1);
    assert(editek_ui_radio_group_draw(0, &group) == -1);

    editek_ui_radio_group_init(&group, UINT32_MAX - 10u, 0u, 18u, 20u,
                               labels, 3u, 0u);
    assert(!editek_ui_radio_group_valid(&group));

    editek_ui_radio_group_init(&group, 0u, UINT32_MAX - 10u,
                               80u, 20u, labels, 3u, 0u);
    assert(!editek_ui_radio_group_valid(&group));

    editek_ui_radio_group_init(&group, 0u, 0u, 80u, 20u,
                               labels, UINT32_MAX, 0u);
    assert(!editek_ui_radio_group_valid(&group));
}


static void test_slider(void) {
    editek_ui_slider_t slider;
    editek_ui_slider_init(&slider, 10u, 12u, 100u, 20u,
                          0u, 100u, 50u);
    assert(editek_ui_slider_valid(&slider));
    assert(slider.value == 50u);
    assert(editek_ui_slider_contains(&slider, 10, 12));
    assert(editek_ui_slider_contains(&slider, 109, 31));
    assert(!editek_ui_slider_contains(&slider, 110, 12));
    assert(!editek_ui_slider_contains(&slider, 10, 32));
    assert(!editek_ui_slider_contains(&slider, -1, 20));
    assert(!editek_ui_slider_contains(&slider, 20, -1));
    assert(editek_ui_slider_value_at(&slider, 10) == 0u);
    assert(editek_ui_slider_value_at(&slider, 60) == 50u);
    assert(editek_ui_slider_value_at(&slider, 109) == 100u);
    assert(editek_ui_slider_value_at(&slider, -1) == 0u);
    assert(editek_ui_slider_value_at(&slider, 500) == 100u);

    edi_window_event_t key = {
        EDI_WINDOW_EVENT_KEY, 0, 0, 0x4Du, EDI_KEY_STATE_DOWN
    };
    assert(!editek_ui_slider_handle_key(&slider, &key, 0));
    assert(editek_ui_slider_handle_key(&slider, &key, 1));
    assert(slider.value == 51u);
    key.key = 0x4Bu;
    assert(editek_ui_slider_handle_key(&slider, &key, 1));
    assert(slider.value == 50u);
    key.key = 0x47u;
    assert(editek_ui_slider_handle_key(&slider, &key, 1));
    assert(slider.value == slider.minimum);
    assert(!editek_ui_slider_handle_key(&slider, &key, 1));
    key.key = 0x4Fu;
    assert(editek_ui_slider_handle_key(&slider, &key, 1));
    assert(slider.value == slider.maximum);
    assert(!editek_ui_slider_handle_key(&slider, &key, 1));
    slider.value = 50u;
    key.key = 0x4Du;
    slider.value = slider.maximum;
    assert(!editek_ui_slider_handle_key(&slider, &key, 1));
    slider.value = slider.minimum;
    key.key = 0x4Bu;
    assert(!editek_ui_slider_handle_key(&slider, &key, 1));
    slider.enabled = 0u;
    key.key = 0x4Du;
    assert(!editek_ui_slider_handle_key(&slider, &key, 1));
    key.key = 0x47u;
    assert(!editek_ui_slider_handle_key(&slider, &key, 1));
    key.key = 0x4Fu;
    assert(!editek_ui_slider_handle_key(&slider, &key, 1));
    slider.enabled = 1u;
    assert(!editek_ui_slider_handle_key(&slider, &key, 0));

    edi_window_event_t down = mouse_event(35, 20, EDI_UI_MOUSE_LEFT_BUTTON);
    edi_window_event_t held = mouse_event(100, 20, EDI_UI_MOUSE_LEFT_BUTTON);
    edi_window_event_t up = mouse_event(109, 20, 0u);
    assert(editek_ui_slider_handle_event(&slider, &down));
    assert(slider.value == 25u && slider.dragging);
    assert(editek_ui_slider_handle_event(&slider, &held));
    assert(slider.value == 90u && slider.dragging);
    assert(editek_ui_slider_handle_event(&slider, &up));
    assert(slider.value == 100u && !slider.dragging);

    down = mouse_event(109, 20, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(109, 20, 0u);
    assert(!editek_ui_slider_handle_event(&slider, &down));
    assert(!editek_ui_slider_handle_event(&slider, &up));

    down = mouse_event(500, 500, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(60, 20, 0u);
    assert(!editek_ui_slider_handle_event(&slider, &down));
    assert(!editek_ui_slider_handle_event(&slider, &up));
    assert(slider.value == 100u);

    slider.enabled = 0u;
    slider.dragging = 1u;
    assert(!editek_ui_slider_handle_event(&slider, &held));
    assert(!slider.dragging);
    assert(slider.value == 100u);

    editek_ui_slider_init(&slider, 0u, 0u, 15u, 20u, 0u, 100u, 50u);
    assert(!editek_ui_slider_valid(&slider));
    assert(!editek_ui_slider_contains(&slider, 0, 0));
    assert(editek_ui_slider_draw(1, &slider) == -1);
    assert(editek_ui_slider_draw(0, &slider) == -1);

    editek_ui_slider_init(&slider, 0u, 0u, 100u, 20u, 10u, 10u, 10u);
    assert(!editek_ui_slider_valid(&slider));

    editek_ui_slider_init(&slider, UINT32_MAX - 10u, 0u,
                          16u, 20u, 0u, 10u, 5u);
    assert(!editek_ui_slider_valid(&slider));

    editek_ui_slider_init(&slider, 0u, UINT32_MAX - 10u,
                          100u, 20u, 0u, 10u, 5u);
    assert(!editek_ui_slider_valid(&slider));
}


static void test_focus_group(void) {
    const uint8_t enabled[] = {1u, 0u, 1u, 1u};
    editek_ui_focus_group_t group;
    editek_ui_focus_group_init(&group, enabled, 4u, 0u);
    assert(group.focused == 0u);
    assert(editek_ui_focus_group_set(&group, 3u));
    assert(group.focused == 3u);
    assert(!editek_ui_focus_group_set(&group, 3u));
    assert(!editek_ui_focus_group_set(&group, 1u));
    assert(!editek_ui_focus_group_set(&group, 4u));
    assert(editek_ui_focus_group_clear(&group));
    assert(group.focused == UINT32_MAX);
    assert(!editek_ui_focus_group_clear(&group));
    editek_ui_focus_group_init(&group, enabled, 4u, 0u);
    assert(editek_ui_focus_group_advance(&group, 0));
    assert(group.focused == 2u);
    assert(editek_ui_focus_group_advance(&group, 0));
    assert(group.focused == 3u);
    assert(editek_ui_focus_group_advance(&group, 0));
    assert(group.focused == 0u);
    assert(editek_ui_focus_group_advance(&group, 1));
    assert(group.focused == 3u);
    assert(editek_ui_focus_group_advance(&group, 1));
    assert(group.focused == 2u);
    assert(editek_ui_focus_group_advance(&group, 1));
    assert(group.focused == 0u);
    assert(editek_ui_focus_group_advance(&group, 1));
    assert(group.focused == 3u);

    const uint8_t none[] = {0u, 0u};
    editek_ui_focus_group_init(&group, none, 2u, 0u);
    assert(group.focused == UINT32_MAX);
    assert(!editek_ui_focus_group_advance(&group, 0));
    editek_ui_focus_group_init(&group, enabled, 4u, UINT32_MAX);
    assert(editek_ui_focus_group_advance(&group, 0));
    assert(group.focused == 0u);
    editek_ui_focus_group_init(&group, enabled, 4u, 0u);
    assert(editek_ui_focus_group_advance(&group, 1));
    assert(group.focused == 3u);
    editek_ui_focus_group_init(&group, enabled, 4u, 0u);
    edi_window_event_t tab = {
        EDI_WINDOW_EVENT_KEY, 0, 0, 0x0Fu, EDI_KEY_STATE_DOWN
    };
    assert(editek_ui_focus_group_handle_key(&group, &tab, 0));
    assert(group.focused == 2u);
    assert(editek_ui_focus_group_handle_key(&group, &tab, 0));
    assert(group.focused == 3u);
    assert(editek_ui_focus_group_handle_key(&group, &tab, 0));
    assert(group.focused == 0u);
    assert(editek_ui_focus_group_handle_key(&group, &tab, 1));
    assert(group.focused == 3u);
    tab.buttons = EDI_KEY_STATE_UP;
    assert(!editek_ui_focus_group_handle_key(&group, &tab, 0));

}

int main(void) {
    test_button();
    test_checkbox();
    test_text_input();
    test_radio_group();
    test_slider();
    test_focus_group();
    puts("EDITEK SDK UI control tests: PASS");
    return 0;
}
