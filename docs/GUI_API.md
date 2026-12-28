# EDITEK OS Native GUI API

Native applications can create process-owned desktop windows and draw into
off-screen RGB surfaces through the EDITEK syscall ABI. The SDK declarations
are in `sdk/include/editek/syscall.h`.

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
                                0x00FFFFFF) < 0) return 1;
    if (editek_window_present(window) < 0) return 1;

    /* Continue the application's event loop here. Returning from the entry
       point releases its windows automatically. */
    return 0;
}
```

## Current limits

- Up to eight windows can be active at once.
- Content surfaces are limited to 80–640 pixels wide and 60–480 pixels high.
- Surface colors use `0x00RRGGBB`.
- Drawing supports filled rectangles and a compact 5×7 text font.
- Window handles are scoped to the creating process. Other processes cannot
  draw into or close those windows.
- Windows are composited over the built-in desktop when presented. Closing a
  window or exiting its owner process releases its surface.

Keyboard and mouse event delivery, resizing, user-controlled dragging,
clipboard integration between windows, shared-memory surfaces, and a complete
widget toolkit are future milestones. The current API is a native drawing and
presentation foundation, not yet a full desktop application framework.
