# EDITEK OS native application window API

The native SDK exposes process-owned window surfaces through the syscall ABI. Applications can create a window, draw filled rectangles and compact text into its off-screen surface, present it to the desktop compositor, and close it.

Include `<editek/syscall.h>`.

## Example

```c
#include <editek/syscall.h>

int main(void) {
    int window = editek_window_create("MY EDITEK APP", 320, 200);
    if (window < 0) return 1;

    edi_window_rect_t background = {
        .x = 0, .y = 0, .width = 320, .height = 200,
        .color = 0x00182438
    };
    if (editek_window_fill_rect(window, &background) < 0) return 1;
    if (editek_window_draw_text(window, 12, 12, "HELLO EDITEK",
                                0x00FFFFFFu) < 0) return 1;
    if (editek_window_present(window) < 0) return 1;

    for (;;) {
        edi_window_event_t event;
        int status = editek_window_poll_event(window, &event);
        if (status < 0) break;
        if (status == 0) {
            (void)editek_yield();
            continue;
        }
        if (event.type == EDI_WINDOW_EVENT_CLOSE_REQUEST ||
            (event.type == EDI_WINDOW_EVENT_KEY_DOWN && event.code == 0x01u))
            break;
        /* event.code contains raw keyboard make scancodes. */
    }
    (void)editek_window_close(window);
    return 0;
}
```

## Current limits

- Up to eight application windows can be active at once.
- Content surfaces are limited to 80–640 pixels wide and 60–480 pixels high.
- Surface colors use `0x00RRGGBB`.
- Drawing supports filled rectangles and a compact 5×7 text font.
- Window handles are scoped to the creating process. Other processes cannot draw into or close those windows.
- Windows are composited over the built-in desktop when presented. The most recently created or clicked window receives focus and is drawn above older windows; presenting updated content does not steal focus. Drag a window by its title bar; movement is clamped to the framebuffer bounds. Drag the bottom-right resize grip to change its dimensions within the supported size and screen limits.
- `editek_window_poll_event(handle, &event)` retrieves queued key, mouse-move, mouse-button, and close-request events. Keyboard events include make and break state for PS/2 set-1 scancodes; bit 8 of the code marks an E0-prefixed extended key. The modifiers field reports Shift, Ctrl, Alt, and Caps Lock. Mouse coordinates are relative to the window's client area.
- Each window has a 16-event queue. When full, the oldest event is discarded so new input remains responsive. Polling returns 1 when an event is copied, 0 when the queue is empty, and -1 for an invalid handle or user buffer.
- Clicking the title-bar close control sends a close-request event; the application must close its own window. Closing a window or exiting its owner process releases its surface.

Pause/Break sequence decoding, configurable keyboard layouts and Unicode input, mouse wheel support, user-controlled resizing beyond the bounded corner grip, clipboard integration between windows, shared-memory surfaces, and a complete widget toolkit are future milestones. The current API is a native drawing and presentation foundation, not yet a full desktop application framework.

CI runs host-side manager tests and compiles the kernel. It does not boot or test generated ISO files; the owner performs all ISO testing later.
