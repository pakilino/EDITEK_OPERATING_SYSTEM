# EDITEK OS window manager

## Scope

The window manager is a freestanding kernel-side component used by the framebuffer desktop shell. It owns window geometry and visibility state; the shell remains responsible for drawing each built-in application's client content.

The manager has a fixed capacity of `EDI_WM_MAX_WINDOWS` (16) and uses monotonically assigned nonzero window IDs. Destroying a window releases its slot; a later window receives a new ID.

## API and invariants

- `edi_wm_init()`: initializes an empty manager for a specified usable screen area.
- `edi_wm_create()`: creates a visible window, clamps dimensions and position to the manager bounds, and raises it.
- `edi_wm_destroy()`: clears a live window record.
- `edi_wm_focus()`: raises a visible, non-minimized window.
- `edi_wm_move()`: changes position while keeping the window inside the usable screen.
- `edi_wm_resize()`: clamps size to the remaining screen area from the window's current origin.
- `edi_wm_minimize()`: hides the window and marks it minimized.
- `edi_wm_maximize()`: saves the current geometry once and expands the window to the manager's full usable area.
- `edi_wm_restore()`: restores saved geometry when maximized, makes a minimized window visible, and raises it.
- `edi_wm_hit_test()`: returns the topmost visible window ID containing a point, or -1 when no window is hit.
- `edi_wm_get()`: retrieves a read-only record for a live window ID.

The manager enforces minimum dimensions of 120x80 where the screen area permits. On smaller displays, the minimum is reduced to the available dimension. Position and size changes are clamped to prevent windows extending beyond the configured usable area. Z-order values are normalized before integer rollover.

## Framebuffer shell integration

The shell maps its built-in application IDs to manager window IDs:

1. Files
2. Settings
3. About
4. Diagnostics
5. Installer

Opening an application creates its window if needed, otherwise restores and focuses its existing window. New windows are offset in a cascade so they are not all hidden behind one another. Pointer hit-testing selects the active application; title-bar controls move, minimize, maximize/restore, or close the selected window. The bottom taskbar is excluded from the manager's usable height so a maximized window does not cover it. Tab cycles through visible windows when the Start menu and file-entry mode are inactive.

Application client drawing is clipped to the window's client rectangle. The desktop redraws visible windows in ascending z-order so the focused window appears on top.

## Current limitations

- The shell currently creates at most one window per built-in application type.
- Files/editor selection, directory, preview, and installer state remain global kernel variables rather than per-window state.
- Taskbar entries are pinned application shortcuts, not a dynamic button for every open window.
- Built-in windows are not yet backed by independent user-mode processes.
- The manager and geometry behavior have host-side unit tests, but interactive framebuffer behavior has not been validated by booting an ISO. The owner has reserved ISO testing for later manual testing; CI must remain build-only for ISO artifacts.
