#include <assert.h>
#include <stdio.h>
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

int main(void) {
    test_button();
    test_checkbox();
    puts("EDITEK SDK UI control tests: PASS");
    return 0;
}
