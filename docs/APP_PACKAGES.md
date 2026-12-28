# EDITEK Application Packages

EDITEK uses the .edp package container to install applications into the
/APPLICATIONS/<app-id>/ directory on an EDITEKFS volume.

## Current package contents

Version 1 packages contain:

- A fixed 64-byte header with package version, target architecture, manifest
  location, executable location, lengths, and checksum.
- A fixed 136-byte manifest with application ID, display name, version, and
  .EDX executable filename.
- One x86-64 executable image.

The .EDX payload uses the native EDITEK executable format (EDITEKX1), not
ELF at runtime. Its fixed 64-byte header identifies the format version,
architecture, entry point, segment table, image length, and checksum. Each
40-byte segment descriptor records its virtual address, file range, memory
size, permissions, and required page alignment. The kernel validates segment
bounds, non-overlap, entry-point permissions, and W^X before mapping the image.
Legacy ELF64 .EDX files remain loadable during the transition, but new SDK
packages use native EDITEKX1 images.

Manifest versions use numeric major.minor.patch components. Updates must have a strictly newer version; same-version replacements and downgrades are rejected. The package uses an FNV-1a 64-bit checksum to detect accidental corruption.
It is not a cryptographic publisher signature and does not prove who created
the package. Signed packages and publisher trust are future work.

## Build the package tool

Build the host-side executable converter and package creator:

    make edxpack
    make edipack

The SDK first links a static ELF intermediate, then converts it to the native
.EDX format with `build/edxpack INPUT.ELF OUTPUT.EDX`.

Create a package from an EDITEK-compatible .EDX executable:

    build/edipack --id calculator --name "EDITEK Calculator" --version 1.0.0 --executable build/calculator.EDX --output build/calculator.EDP

The executable filename inside the package defaults to the uppercased
application ID plus .EDX. Supply --executable-name NAME.EDX to override it.

The tool validates the native EDITEKX1 header, segment table, file ranges,
user address ranges, entry point, checksum, and W^X permissions before packaging.

## Install on EDITEK OS

The Applications window provides the package browser with F7. It scans
detected FAT32 partition root directories for .EDP files. Select a package
and press Enter to install it. If the package ID is already installed, Enter
replaces its executable and manifest through the staged update path while
preserving the application's private data. Installed applications then appear
in the Applications list opened with F6 and can be launched from there.

The package manager accepts only strictly newer major.minor.patch versions when replacing an installed application's executable and
manifest from a newly validated .EDP package. The replacement is staged in the
application directory and renamed into place with rollback attempts if a rename
fails. The application's `/USER/APPDATA/<app-id>` directory is preserved.
The package format checksum detects accidental corruption but does not
authenticate the publisher.

Uninstall removes the installed application package but deliberately keeps
`/USER/APPDATA/<app-id>` so personal documents are not deleted with the app.
The QEMU Notepad integration checks that its saved note remains readable after
uninstall on both the first and second boot.

Current import limitations:

- FAT32 is read-only.
- Only root-directory 8.3 filenames are enumerated.
- Nested directories and long filenames are not supported.
- Package discovery uses the existing ATA storage driver; USB mass storage is
  not yet implemented.

The installer writes the executable and manifest to EDITEKFS. The executable
is stored using the filesystem's multi-sector file extents and loaded into an
isolated process address space when launched.

## Tests

Run the package creator tests with:

    make test-edxpack
    make test-edipack

The kernel-side package validation, FAT32 import, installation, process-load,
and scheduler tests are also included in the GitHub Actions workflow.

The QEMU integration test builds a separate FAT32 volume containing the Notepad
`.EDP` package and imports it through the Applications-manager installation
path. It launches the installed app through the manager, exercises keyboard
input and save/load in its private app-data directory, verifies clipboard copy,
and closes the app through its window-close event. A second boot verifies that
the saved note persisted and repeats the package import and lifecycle checks.
This test covers the supported virtual IDE/FAT32 path; it is not a claim of USB
mass-storage or broad physical-hardware support.


## EDITEK application SDK starter

A minimal freestanding C application SDK is provided under sdk/:

- sdk/include/editek/syscall.h exposes process, serial output, file, directory,
  directory-creation, and remove syscalls.
- sdk/runtime/start.S provides the application entry point.
- sdk/linker.ld creates a static x86-64 ELF image with separate executable and
  writable load segments.

Build the Hello application and its .EDP package:

    make example-hello-package

Run the SDK/package integration test:

    make test-sdk

The current user ABI uses interrupt vector 0x80. WRITE accepts up to 128 bytes
per call; the SDK wrapper splits longer messages into bounded calls. The
current syscall surface is intentionally small and will grow as the kernel
adds validated file, memory, window, and input services.


The SDK exposes filesystem access through OPEN, READ, WRITE_FILE, READDIR, MKDIR, REMOVE, SEEK, TRUNCATE, RENAME, COPY_FILE, and CLOSE. It also exposes a shared system clipboard through CLIPBOARD_SET and CLIPBOARD_GET.

OPEN supports READ and WRITE access. CREATE may be combined with WRITE to
create a missing file in an existing parent directory; an existing file is
left unchanged and is not truncated. DIRECTORY opens an existing directory
for enumeration and cannot be combined with other flags.
Paths are absolute and confined to the installed application's private
`/USER/APPDATA/<app-id>` root. The root is provisioned when the package is
installed. For example:

    editek_mkdir("/USER/APPDATA/<app-id>/PROJECTS");
    int fd = editek_open("/USER/APPDATA/<app-id>/PROJECTS/NOTES.TXT",
                         EDI_OPEN_READ_WRITE | EDI_OPEN_CREATE);
    char data[128];
    int64_t count = editek_read(fd, data, sizeof(data));
    if (count > 0) {
        editek_seek(fd, 0);       /* SEEK_SET, within the current file size */
        editek_truncate(fd, 0);   /* shrink to empty before rewriting */
        editek_write_file(fd, data, (size_t)count);
    }
    editek_close(fd);

    int directory = editek_opendir("/USER/APPDATA/<app-id>");
    editek_dirent_t entry;
    while (editek_readdir(directory, &entry) == 1) {
        /* entry.type and entry.name[0..entry.name_length) describe one child. */
    }
    editek_close(directory);

    editek_mkdir("/USER/APPDATA/<app-id>/ARCHIVE");
    editek_rename("/USER/APPDATA/<app-id>/PROJECTS/NOTES.TXT",
                  "/USER/APPDATA/<app-id>/ARCHIVE/NOTES.TXT");
    editek_copy_file("/USER/APPDATA/<app-id>/ARCHIVE/NOTES.TXT",
                     "/USER/APPDATA/<app-id>/ARCHIVE/NOTES-COPY.TXT");
    editek_remove("/USER/APPDATA/<app-id>/ARCHIVE/NOTES-COPY.TXT");
    editek_remove("/USER/APPDATA/<app-id>/PROJECTS"); /* now empty */

RENAME moves or renames a file or directory atomically when the destination
parent exists. It rejects name collisions and directory cycles. COPY_FILE
copies a file's complete binary contents and size into an existing destination
directory, rejecting non-file sources and name collisions. REMOVE deletes
files or empty directories. It refuses the filesystem root, non-empty
directories, and nodes that still have an open process descriptor.

Directory reads return one fixed 32-byte entry at a time. The entry type is
1 for directory and 2 for file; name_length gives the number of name bytes.

Reads and writes are chunked to the kernel's bounded 512-byte syscall buffer.
SEEK sets an absolute descriptor offset no greater than the current file size.
TRUNCATE changes the file size and zero-fills any extension. Writes update
files at the descriptor's current offset. CREATE only creates
files in an existing directory; MKDIR creates one directory inside an existing
parent. Parent-directory creation in one operation, permissions, and asynchronous file I/O are not
exposed to applications yet.


## Native SDK UI controls

The SDK includes `editek/ui.h`, a small reusable control layer for native
applications. It provides buttons, checkboxes, bounded single-line text inputs,
radio groups, sliders, and focus traversal:
- Window-local hit testing with half-open bounds.
- Normal, hover, pressed, and disabled button states.
- Mouse press/release tracking, including cancellation when the pointer is
  released outside a control or the press began outside it.
- Enter/Space keyboard activation for buttons and checkboxes.
- Arrow-key selection for radio groups and bounded slider adjustment; Home/End jump to the first/last radio option or slider limit.
- Tab/Shift+Tab traversal across caller-owned enabled controls.
- Bounded text editing with Backspace, Delete, Left/Right, Home, and End.
- Drawing through the native window rectangle and text syscalls.

A typical application initializes a button, forwards mouse events from
`editek_window_poll_event` to `editek_ui_button_handle_event`, forwards
focused key events to `editek_ui_button_handle_key`, redraws the control when
its state changes, and calls `editek_window_present` after drawing. Buttons
and checkboxes support Enter/Space, radio groups support arrow-key selection,
and sliders support arrow-key value adjustment. The focus-group helper
provides wrapping traversal over caller-owned enabled controls. Applications
remain responsible for connecting the focused index to each control, layout,
accessibility, and presentation.

Run the host-side hit-testing, keyboard, focus, and event-state tests with:

    make test-sdk-ui

This is an initial SDK control layer, not yet a complete widget toolkit.
Multi-line text editing, menus, scroll views, automatic focus-to-control
wiring, accessibility services, and a standardized theme system remain future
work.

## Native application windows and input events

The freestanding SDK exposes a first native window surface through
`sdk/include/editek/syscall.h`. An application can create a window, draw
rectangles and text, present the surface, and poll its own event queue:

```c
int window = editek_window_create("My application", 480, 300);
if (window > 0) {
    edi_window_rect_t background = {0, 0, 480, 300, 0x00182438u};
    (void)editek_window_fill_rect(window, &background);
    (void)editek_window_draw_text(window, 16, 16, "HELLO EDITEK",
                                  0x00FFFFFFu);
    (void)editek_window_present(window);

    edi_window_event_t event;
    while (editek_window_poll_event(window, &event) == 1) {
        if (event.type == EDI_WINDOW_EVENT_CLOSE) break;
        if (event.type == EDI_WINDOW_EVENT_RESIZE) {
            /* event.x and event.y contain the new surface width and height. */
        }
    }
    (void)editek_window_close(window);
}
```

Window events currently include focus, blur, key, text, mouse, close-request,
and resize. KEY events carry the Set-1 scan code in `key` and use `buttons` for
key state (`1` pressed, `0` released). TEXT events carry a translated ASCII
character in `key`; the current US keyboard mapping supports Shift and Caps
Lock, plus Backspace, Tab, and Enter. Unicode input methods and configurable
keyboard layouts are future work. Clipboard data is a shared 512-byte binary buffer; reads are bounded by the
requested capacity, and invalid user buffers are rejected without changing the
stored contents. The desktop also intercepts Alt+Tab to cycle
through open windows, Alt+F4 to send a close-request event, and Ctrl+W to send
the same close request. These shortcuts request application closure; they do
not forcibly terminate the process. If the event output buffer is invalid, polling returns an error and
leaves the pending event queued so the application can retry with a valid buffer. Mouse coordinates are relative to the application surface. The desktop
supports moving windows by dragging the title bar and resizing them from the
bottom-right grip. A resize preserves the existing overlapping pixels,
initializes newly exposed pixels, and sends a resize event to the owning
process. Applications should redraw after receiving that event if their layout
depends on the surface dimensions.

The current window system is an early single-desktop implementation with a
bounded number of surfaces. It supports minimize, maximize/restore, title-bar
movement, bottom-right resizing, and taskbar restoration while preserving the
application process and surface. Application-controlled decorations,
clipboard integration, and a complete widget toolkit remain future work.

The desktop title bar also provides a maximize/restore control. Maximizing
resizes the application surface to the available framebuffer area within the
window manager's supported surface bounds; restoring returns the original
position and dimensions. Both transitions preserve overlapping pixels and
deliver a resize event so the application can update its layout.

### System clipboard

The SDK exposes a shared 512-byte binary clipboard:

```c
static const char copied[] = "EDITEK";
char pasted[EDI_CLIPBOARD_MAX];
int64_t stored = editek_clipboard_set(copied, sizeof(copied) - 1u);
int64_t received = editek_clipboard_get(pasted, sizeof(pasted));
```

SET returns the number of bytes stored; GET returns the number of bytes copied,
which may be shorter than the stored data when the supplied capacity is smaller.
The data is not NUL-terminated. Passing a zero-length SET clears the clipboard.
Invalid application-memory buffers are rejected, and a failed operation does
not consume or alter the existing clipboard contents.


### Cooperative scheduling and the Notepad sample

Native applications can call `editek_yield()` when they have no events to
process. This voluntarily gives the scheduler an opportunity to run another
thread instead of busy-spinning.

The repository includes an installable `EDITEK Notepad` sample package. It
creates a native window with a multiline editing buffer, a visible insertion
cursor, vertical and horizontal viewport scrolling, and keyboard navigation.
Left/Right move by character; Up/Down move between lines; Home/End move to the
current line boundary; Backspace and Delete edit around the cursor. It saves
and loads `/USER/APPDATA/notepad/NOTES.TXT` and uses Ctrl+C/Ctrl+V with the
shared clipboard. Ctrl+S saves, Ctrl+O opens, and Alt+F4 or Ctrl+W requests
orderly application closure. The editor buffer is currently limited to 4095
bytes and the clipboard transfers at most 512 bytes per operation.


### User heap

Each loaded application receives a bounded user heap after its ELF load
segments and before a guard page protecting the user stack. The current limit
is 64 MiB per process. `editek_brk(NULL)` queries the current break;
`editek_brk(new_break)` grows or shrinks it, and `editek_sbrk(bytes)` returns
the previous break after a successful adjustment. Newly committed pages are
user-writable and non-executable. The API returns `(void *)-1` for invalid
requests or allocation failure.


### SDK heap allocator

The SDK provides `editek_malloc`, `editek_free`, `editek_calloc`, and
`editek_realloc`. The allocator obtains aligned memory from the process user
heap, reuses freed blocks, splits large free blocks, and coalesces adjacent
free blocks. Its allocator metadata is process-local; the underlying heap is
bounded by the per-process limit and allocation failure returns `NULL`.


### Standard C runtime subset

The SDK also supplies `<stdlib.h>` allocation wrappers and a freestanding
`<string.h>` implementation covering memory copy/move/set/compare and common
string operations. The current standard-library surface is intentionally
small; it does not yet include formatted I/O, locale, or the full ISO C library.


### Application permissions

Packages declare the capabilities they need with `edipack --permissions`.
The supported permissions are `window`, `file-read`, `file-write`,
`clipboard-read`, and `clipboard-write`. If omitted, the package receives
no optional capabilities. The kernel applies the manifest to the new process
and checks permissions at syscall boundaries: file open/read/write and
directory mutation, window operations, and clipboard access are denied when
the corresponding capability is absent. Yield, process exit, and user-heap
management remain available to every application.

For example, the Notepad sample requests window, file read/write, and clipboard
read/write access. Unknown permission bits are rejected when validating a
package.


### Per-application data isolation

Every installed package receives a private data directory at
`/USER/APPDATA/<app-id>`. File open, create, read, write, directory, copy,
rename, and remove syscalls are confined to that directory. Applications
cannot use a sibling app's data directory or system paths even when they have
file-read and file-write capabilities. Uninstalling an application removes
its executable and manifest but preserves its private data directory.


### Applications manager

The desktop Applications view lists installed packages by their manifest display
name and version. Press Enter to launch the selected application. Press D and
then Enter to confirm uninstall; Escape cancels. Uninstall removes the package
executable and manifest while preserving the application's private data folder.
F7 opens the external-package import view.

The built-in Task Manager opens with F8 or from the Start menu on displays tall
enough to show the additional entry. It lists application process IDs, names,
states, and committed user-heap usage, and shows the selected process's private
data root. Press E and then Enter to confirm an exit request; Escape
cancels the confirmation. The request is cooperative: the kernel honors it at
the application's next syscall boundary, closes its windows, and reclaims the
process after its threads exit. An application that remains in user code
without making another syscall may remain in the STOPPING state; this is not a
forced termination mechanism.


The editor text-buffer operations and line-navigation behavior are covered by
`make test-notepad-editor`.

The complete binary layout and validation rules are specified in
[`docs/EXECUTABLE_FORMAT.md`](EXECUTABLE_FORMAT.md).

The kernel now saves and restores x87/MMX/SSE state across scheduler switches. SDK applications remain integer-only until end-to-end kernel/QEMU SIMD execution validation is completed and compiler flags are enabled.

