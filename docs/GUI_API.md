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
- The title bar can be dragged with the mouse. The close button queues a
  close-request event for the application.
- Focused windows receive queued keyboard and mouse events through
  `editek_window_poll_event`.

## Window events

`editek_window_poll_event(handle, &event)` returns 1 when it supplies an event,
0 when the queue is empty, and -1 for an invalid handle or buffer. Event types
are `EDI_WINDOW_EVENT_FOCUS`, `BLUR`, `KEY`, `MOUSE`, and `CLOSE`.
Mouse coordinates are relative to the window's content surface. The key field
contains the keyboard driver's key value; the buttons field is a bitmask.

Resizing, blocking event waits, shared-memory surfaces, and a complete widget
toolkit remain future milestones. Applications should poll events as part of
their own event loop. The current API is a native drawing and input foundation,
not yet a full desktop application framework.
