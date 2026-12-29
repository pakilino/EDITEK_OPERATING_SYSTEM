#include <editek/syscall.h>

int main(void) {
    int window = editek_window_create("EDITEK WINDOW DEMO", 320u, 200u);
    if (window < 0) return 1;

    edi_window_rect_t background = {
        .x = 0u, .y = 0u, .width = 320u, .height = 200u,
        .color = 0x00182438u
    };
    if (editek_window_fill_rect(window, &background) < 0 ||
        editek_window_draw_text(window, 12u, 12u,
                                "EDITEK NATIVE WINDOW", 0x00FFFFFFu) < 0 ||
        editek_window_draw_text(window, 12u, 32u,
                                "CLICK CLOSE OR PRESS ESC", 0x00A8D8FFu) < 0 ||
        editek_window_present(window) < 0) {
        (void)editek_window_close(window);
        return 1;
    }

    for (;;) {
        edi_window_event_t event;
        int result = editek_window_poll_event(window, &event);
        if (result < 0) break;
        if (!result) {
            (void)editek_yield();
            continue;
        }
        if (event.type == EDI_WINDOW_EVENT_CLOSE_REQUEST ||
            (event.type == EDI_WINDOW_EVENT_KEY_DOWN && event.code == 0x01u))
            break;
        if (event.type == EDI_WINDOW_EVENT_MOUSE_BUTTON) {
            (void)editek_window_draw_text(window, 12u, 56u,
                                          "MOUSE INPUT RECEIVED",
                                          0x00FFFFFFu);
            (void)editek_window_present(window);
        }
        if (event.type == EDI_WINDOW_EVENT_KEY_DOWN) {
            (void)editek_window_draw_text(window, 12u, 80u,
                                          "KEYBOARD INPUT RECEIVED",
                                          0x00FFFFFFu);
            char typed[2] = {
                editek_keycode_to_ascii(event.code, event.modifiers), 0
            };
            if (typed[0])
                (void)editek_window_draw_text(window, 12u, 104u,
                                              typed, 0x00A8D8FFu);
            (void)editek_window_present(window);
        }
    }

    (void)editek_window_close(window);
    return 0;
}
