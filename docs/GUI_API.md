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

## Initial SDK controls

The SDK's `editek/ui.h` provides reusable button, checkbox, single-line text-input, radio-group, and slider primitives.
Controls use window-local mouse coordinates and are driven by events polled by
the application; they do not own the window or event loop.

- Buttons support normal, hover, pressed, and disabled states. Activation
  requires the left-button press to begin and end inside the button; focused
  buttons also activate with Enter or Space.
- Checkboxes support checked and unchecked values. A value toggles only when
  a left-button press begins and ends inside the checkbox hit target, or when
  a focused checkbox receives Enter or Space and releases the key; blur cancels a pending activation.
- Text inputs edit a caller-owned, bounded, NUL-terminated buffer. They support
  mouse focus, blur, printable ASCII text events, backspace, delete, and
  left/right/home/end cursor navigation. Rendering scrolls horizontally to
  keep the caret visible.
- Radio groups provide one selected option from a caller-owned label array;
  selection changes only when a pointer press and release target the same row,
  or when a focused group receives an arrow key (with wraparound), or Home/End to select the first/last option.
- Sliders map pointer position to a bounded unsigned range and support dragging;
  focused sliders also respond to arrow keys in one-unit increments and Home/End to jump to the minimum/maximum.
  drawing shows the filled range and thumb, while invalid ranges are rejected.
- `editek_ui_focus_group_t` provides enabled-control Tab/Shift+Tab traversal. `editek_ui_focus_group_handle_key` handles Tab key-down; `editek_ui_focus_group_set` assigns focus to a specific enabled control (for example after a pointer click), and `editek_ui_focus_group_clear` removes focus. The application supplies whether Shift is held and routes the resulting index to its controls.
- All controls draw through the existing window rectangle and text syscalls.
  The application must call `editek_window_present` after drawing.
- Host-side hit-testing, editing, bounds, and event-state tests run with
  `make test-sdk-ui`.

These are foundational controls, not a complete widget toolkit. Multi-line text editing, menus, layout, automatic focus-to-control wiring, accessibility, and a standard theme system remain future work.

Resizing, blocking event waits, and shared-memory surfaces also remain future
milestones. The current API is a native drawing and input foundation, not yet
a full desktop application framework.
