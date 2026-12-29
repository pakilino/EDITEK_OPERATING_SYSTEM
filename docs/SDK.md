# EDITEK native application SDK

The initial SDK exposes the syscall ABI currently implemented by the kernel. It is intentionally small and does not depend on Windows APIs, Linux APIs, or a hosted C library.

## Available calls

Include `<editek/syscall.h>`.

- `editek_getpid()` — return the current process ID.
- `editek_write(buffer, length)` — write up to 128 bytes to the kernel diagnostic output.
- `editek_yield()` — yield the current thread to the scheduler.
- `editek_file_read(name, buffer, capacity)` — read a file from the application's private data directory.
- `editek_file_write(name, buffer, length)` — create or replace a file in the application's private data directory.
- `editek_file_delete(name)` — remove a file from the application's private data directory.
- `editek_brk(new_break)` — query or set the current process heap break; pass null to query.
- `editek_sbrk(bytes)` — grow the heap and return the previous break.
- `editek_file_list(entries, capacity)` — enumerate regular files in the application's private data directory; each `edi_file_entry_t` contains a filename and byte size.
- `editek_clipboard_set(data, length)` — replace the system clipboard, requiring `clipboard-write`.
- `editek_clipboard_get(buffer, capacity)` — copy clipboard bytes into the caller's buffer, requiring `clipboard-read`.
- `editek_exit(code)` — request process exit.
- `editek_window_create(title, width, height)` — create a process-owned off-screen window.
- `editek_window_fill_rect(handle, rect)` — fill a clipped rectangle.
- `editek_window_draw_text(handle, x, y, text, color)` — draw compact 5×7 text.
- `editek_window_present(handle)` — request desktop composition.
- `editek_window_close(handle)` — close the calling process's window.
- `editek_window_poll_event(handle, &event)` — poll queued keyboard, mouse, and close-request events.
- `editek_keycode_to_ascii(event.code, event.modifiers)` — translate common US set-1 key-down codes to ASCII, including Shift/Caps Lock and Ctrl-letter control codes.
- Low-level `editek_syscall0/1/2` helpers expose the current syscall register ABI.

The private-file calls are sandboxed to `/HOME/<application-id>/`, accept a single filename component, and transfer at most 512 bytes per call. Packages must request `file-read` and/or `file-write` permissions in their manifest; window operations require the `window` permission. The system clipboard is limited to 512 bytes and is split into `clipboard-read` and `clipboard-write` permissions. Unspecified permissions are denied by default. The heap is bounded to at most 64 MiB per process, grows on demand, and is separated from the user stack by a guard page. New pages are user-writable and non-executable; `editek_brk` returns `(void *)-1` for invalid requests or allocation failure. Package uninstall removes the installed executable and manifest but preserves this private data directory. The SDK supports single-level private-file enumeration, but does not yet expose directory creation, file descriptors, networking, or general dynamic-memory APIs beyond `brk`/`sbrk`, and it does not provide a complete C standard library or POSIX environment. The SDK now includes a small freestanding subset: standard `malloc`, `free`, `calloc`, `realloc`, `abs`, `atoi`, and common string/memory functions. Window drawing is limited to filled rectangles and compact text. Input events expose raw PS/2 set-1 make/break scancodes and mouse events; the helper translates common US-layout keys to ASCII, but Pause/Break sequence decoding, configurable layouts, Unicode input, and mouse-wheel support are not implemented. Title-bar dragging and bounded corner resizing are desktop-managed; applications cannot set custom resize constraints. The SDK string subset includes `memcpy`, `memmove`, `memset`, `memcmp`, `strlen`, `strcmp`, `strncmp`, `strcpy`, `strncpy`, `strcat`, `strchr`, and `strrchr`. The sample is integer-only because the kernel does not yet promise complete user-mode FPU/SSE context management.

## Native window surfaces

Include `<editek/syscall.h>` and use the `editek_window_*` wrappers to create a process-owned surface, draw into it, and present it. The API limits dimensions and validates user pointers; windows are automatically closed when their owning process exits. See [GUI_API.md](GUI_API.md) for a complete example and current limits.

## Build the Hello application

Run:

    make sdk-hello
    make sdk-window-demo
    make sdk-notepad

This produces:

- `build/hello.elf` — static x86-64 ELF toolchain output.
- `build/HELLO.EDX` — native EDITEKX1 executable.
- `build/HELLO.EDP` — EDITEKP1 installable package.

The build validates each ELF with edxpack and validates each native executable while packaging it with edipack. GitHub Actions uploads the Hello, Window Demo, and Notepad packages as separate artifacts.

## Install and launch

Copy `HELLO.EDP` to the root directory of a FAT32 partition using a supported external method. In EDITEK OS, open Files and press F7 to import packages from mounted FAT32 partitions. Press A to open /APPLICATIONS, open the hello folder, select `HELLO.EDX`, and press Enter to launch it.

The Hello sample writes a short message, saves and reads back `hello.txt` in its private application data directory, yields once, and exits. The Window Demo exercises process-owned windows and input events. The Notepad sample allocates a 512-byte text buffer from the SDK heap, loads/saves `NOTE.TXT` in private app storage, supports basic typing and Backspace, saves with Ctrl+S, copies/cuts/pastes the whole note with Ctrl+C/Ctrl+X/Ctrl+V, and closes with Escape. Runtime execution is not performed by CI; the owner performs all ISO testing later.


### Heap allocator

The native SDK provides `editek_malloc`, `editek_free`, `editek_calloc`, and `editek_realloc`, with standard allocation wrappers in `<stdlib.h>`. The process-local allocator uses 16-byte aligned blocks, reuses freed blocks, splits larger blocks, and coalesces adjacent free blocks. It obtains memory from the bounded per-process `brk`/ `sbrk` heap; allocation failure returns `NULL`. This is a small allocator, not a complete hosted C runtime.
