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

    assert(editek_ui_text_input_handle_event(&input, &text_event('c')));
    assert(editek_ui_text_input_handle_event(&input, &text_event('a')));
    assert(editek_ui_text_input_handle_event(&input, &text_event('t')));
    assert(strcmp(buffer, "cat") == 0);
    assert(input.length == 3u && input.cursor == 3u);

    edi_window_event_t key = key_event(0x4Bu);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(input.cursor == 2u);
    assert(editek_ui_text_input_handle_event(&input, &text_event('r')));
    assert(strcmp(buffer, "cart") == 0);

    key = key_event(0x53u);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(strcmp(buffer, "car") == 0);

    key = key_event(0x47u);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(input.cursor == 0u);
    assert(!editek_ui_text_input_handle_event(&input, &text_event(8u)));
    key = key_event(0x4Du);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(editek_ui_text_input_handle_event(&input, &text_event(8u)));
    assert(strcmp(buffer, "ar") == 0);

    key = key_event(0x4Fu);
    assert(editek_ui_text_input_handle_event(&input, &key));
    assert(input.cursor == input.length);

    assert(editek_ui_text_input_handle_event(&input, &text_event('1')));
    assert(editek_ui_text_input_handle_event(&input, &text_event('2')));
    assert(editek_ui_text_input_handle_event(&input, &text_event('3')));
    assert(editek_ui_text_input_handle_event(&input, &text_event('4')));
    assert(editek_ui_text_input_handle_event(&input, &text_event('5')));
    assert(strcmp(buffer, "ar12345") == 0);
    assert(input.length == sizeof(buffer) - 1u);
    assert(!editek_ui_text_input_handle_event(&input, &text_event('6')));
    assert(input.buffer[input.length] == '\0');

    edi_window_event_t blur = {EDI_WINDOW_EVENT_BLUR, 0, 0, 0u, 0u};
    assert(editek_ui_text_input_handle_event(&input, &blur));
    assert(!input.focused);
    assert(!editek_ui_text_input_handle_event(&input, &text_event('x')));

    down = mouse_event(200, 200, EDI_UI_MOUSE_LEFT_BUTTON);
    up = mouse_event(200, 200, 0u);
    assert(!editek_ui_text_input_handle_event(&input, &down));
    assert(!editek_ui_text_input_handle_event(&input, &up));
    assert(!input.focused);

    input.enabled = 0u;
    input.focused = 1u;
    assert(editek_ui_text_input_handle_event(&input, &text_event('x')));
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

int main(void) {
    test_button();
    test_checkbox();
    test_text_input();
    puts("EDITEK SDK UI control tests: PASS");
    return 0;
}
