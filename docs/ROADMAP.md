# EDITEK OS — Unified Completion Specification

EDITEK OS is an independent x86-64 operating system intended to provide a usable graphical desktop on a clearly documented set of supported PCs and virtual machines.

This is one integrated product target, not a sequence of user-facing stages. Work may require multiple engineering commits and automated test runs, but experimental intermediate builds are not to be presented as finished releases. The final release is accepted only when the complete acceptance requirements below pass together.

## Current baseline and honest status

Build #104 remains the preserved historical bootable baseline. The active
development branch is substantially ahead of that snapshot.

The current kernel foundation includes x86-64 paging and address spaces,
physical memory management and a page-backed heap, process/thread lifecycle,
managed scheduling and timer preemption, GDT/TSS/IDT handling, synchronization
and IPC primitives, validated ring-3 ELF loading, and a system-call entry path.
The storage stack includes ATA PIO, GPT/MBR partition discovery, EDITEKFS,
persistent VFS attachment, and multi-sector file extents.

The native application path now has:
- .EDX as the native EDITEKX1 x86-64 executable image, with validated segment permissions, entry point, bounds, alignment, checksum, and W^X; legacy ELF64 loading remains a compatibility path.
- .EDP version-1 packages with a manifest and corruption-detection checksum.
- A host-side edipack package creator and a freestanding C SDK starter.
- User-mode GETPID, serial WRITE, EXIT, and OPEN/READ/WRITE_FILE/READDIR/MKDIR/REMOVE/SEEK/TRUNCATE/RENAME/COPY_FILE/CLOSE calls,
  including create-on-open,
  directory enumeration, single-level mkdir, and removal of files/empty directories.
- Per-process file descriptor tables and VFS absolute-path lookup.
- A shared 512-byte system clipboard with bounded SET/GET syscalls, SDK
  wrappers, invalid-pointer rejection, and a ring-3 QEMU round-trip test.
- Scheduler context switches now preserve x87/MMX/SSE state with aligned FXSAVE/FXRSTOR buffers for managed threads and legacy tasks; host-side two-context XMM preservation is tested in CI, and the managed scheduler selftest now checks per-thread XMM isolation under timer preemption. SDK applications remain integer-only pending full kernel/QEMU SIMD execution validation.
- A cooperative yield syscall and an installable native Notepad sample using
  the window, text-input, file, and clipboard APIs.
- A per-process 64 MiB user heap with brk/sbrk SDK calls, guarded from the user
  stack and validated by a ring-3 allocation/write/shrink selftest.
- An SDK allocator with aligned first-fit allocation, free-block reuse,
  splitting, coalescing, calloc, and realloc; the Notepad sample now uses it.
- A native SDK UI control header with buttons, checkboxes, bounded single-line text inputs, radio groups, sliders, and enabled-control focus traversal. Controls provide window-local hit testing, mouse press/release state, disabled handling, Enter/Space activation on key release with blur cancellation, wrapping arrow-key radio selection plus Home/End first/last selection, slider arrow-key adjustment plus Home/End minimum/maximum jumps, text editing/navigation, and bounded values; host-side regression tests cover keyboard, pointer, focus-loss, state, and bounds behavior. Automatic focus-to-control wiring, multi-line editing, menus, accessibility services, and a standard theme system remain future work.
- A freestanding standard C runtime subset with malloc/free/calloc/realloc and
  common string and memory functions, covered by host-side regression tests.
- Per-application capability manifests and syscall enforcement for file,
  window, and clipboard access, with least-privilege defaults.
- The desktop Applications manager now displays manifest names and versions,
  launches installed packages, and supports confirmed uninstall while
  preserving private application data.
- Native user-mode windows with process-owned pixel surfaces, rectangle/text
  drawing, presentation, focus/key/mouse/close/resize events, title-bar
  dragging, bottom-right pointer resizing, and focus-aware z-order.
- Event polling validates application memory and does not consume a pending
  event when copying to an invalid user buffer fails; the ring-3 QEMU test
  verifies a successful retry receives the original focus event.
- FAT32 read-only package discovery, a graphical Applications package browser,
  VFS-synchronized package install/uninstall, and launching installed
  applications from EDITEKFS.
- QEMU tests for managed timer preemption, ring-3 file/directory syscalls,
  window creation/drawing/event delivery, resize surface preservation,
  rename/move, binary-safe copy, and end-to-end native package installation,
  launch, save/load, clipboard, window-close, clean exit, and removal across
  two persistent-storage boots. Workflow run 52289104541 passed the integrated
  QEMU suite and generated a BIOS/UEFI ISO plus the native Notepad `.EDP`
  package. The test imports the package from a separate FAT32 virtual disk via
  the Applications manager and verifies the user's note survives reboot.

This is meaningful kernel, storage, and application-runtime progress, not a
complete desktop OS. The desktop and window manager remain limited: native
windows now support title-bar minimize and maximize/restore, title-bar dragging,
bottom-right resizing, and taskbar restoration without terminating the owning
process. A complete widget toolkit is still not implemented. Keyboard input now emits ASCII text events for a basic US layout with Shift
and Caps Lock, alongside raw scan-code events; Unicode input methods,
configurable layouts, and a complete text-input service remain future work.
Alt+Tab window cycling, Alt+F4 close requests, and Ctrl+W close requests are
now handled by the window manager. User file permissions are not implemented. FAT32 import currently scans root
directories and 8.3 names only. USB mass storage, networking, audio,
account/permission enforcement, dynamic linking, signed packages, dependency
management, system updates, and recovery remain incomplete. The file-write path uses bounded copy-on-write updates; OPEN with CREATE can
create a missing file in an existing directory. READDIR enumerates directory
entries, MKDIR creates a directory within an existing parent, and REMOVE
deletes files or empty directories while rejecting open nodes and non-empty
directories. SEEK sets an absolute offset within the current file size;
TRUNCATE resizes files with zero-filled extension, RENAME atomically moves or
renames files/directories while rejecting collisions and cycles, and COPY_FILE
duplicates complete binary file contents into an existing directory.
Parent-directory creation and file permissions remain unavailable. The package checksum detects accidental corruption but does not authenticate a publisher.

Do not describe the project as finished or treat a successful build/QEMU smoke
test as proof of full hardware or desktop usability. Keep #104 unchanged as the
historical baseline while the active development branches continue to advance.

## Unified product requirements

### Boot, kernel, CPU and memory
- Reliable BIOS and UEFI boot on the documented x86-64 target set.
- Correct GDT/TSS/IDT setup, exception handling, interrupt routing, and diagnostic fault reporting.
- Physical and virtual memory management, page tables, kernel heap, allocation/free validation, and memory protection.
- Local APIC/PIC and timer support as appropriate to the target platform.
- Preemptive scheduling, threads, process lifecycle, context switching, synchronization, and inter-process communication.
- User/kernel privilege separation, validated system-call interface, process isolation, and safe fault containment.
- Clean initialization, shutdown, and reboot paths.

### Desktop, input and window management
- Reliable keyboard and pointer support with focus, text entry, shortcuts, and navigation.
- A real window manager: multiple windows, focus switching, move, resize, minimize, maximize, close, z-order, clipping, and correct redraw.
- Functional desktop, Start menu, taskbar, notifications, dialogs, menus, and application launching.
- Input routing to the focused application and accessibility-minded keyboard operation.
- Display modes and framebuffer/graphics abstraction appropriate to supported hardware.

### Persistent storage and file explorer
- A block-device interface with safe read/write/error handling.
- Device discovery for the supported virtual and physical storage controllers.
- Partition-table discovery (GPT and MBR where supported) with bounds validation.
- A documented on-disk filesystem with directory traversal, metadata, allocation, file read/write, rename, copy, move, delete, and persistence across reboot.
- A mount/VFS layer, path handling, permissions, cache/flush behavior, and corruption/error handling.
- A fully working graphical file manager with navigation, selection, create/open/edit/copy/move/rename/delete/search, properties, and meaningful error messages.
- No destructive disk operation without explicit confirmation and safeguards.

### Drivers and hardware
- PCI/PCIe enumeration and ACPI platform discovery.
- Driver framework and device/resource management.
- Keyboard and mouse support for the documented USB and legacy paths; USB host controller and HID support.
- Storage drivers for the declared supported controllers.
- Display/graphics support with a documented fallback.
- Audio architecture and supported audio driver(s).
- Power, battery, thermal, and other device support only where hardware interfaces are available and tested.
- Clearly documented supported devices; never claim universal PC compatibility.

### Networking
The networking foundation now includes a caller-owned fixed-size network-device registry with bounded Ethernet transmit/receive callbacks, defensive UDP socket dispatch that rejects invalid callback/payload state; Ethernet II, ARP, IPv4, ICMPv4, UDP, TCP, DHCP, and DNS packet parsing/construction, with an ARP endpoint that learns neighbors, answers requests for the local address, and expires stale cache entries through caller-driven timer ticks, and initiates ARP requests on cache misses and retries IPv4 sends after neighbor resolution; a native ICMP echo responder can queue replies until ARP resolution completes, including validation of every address in multi-address DHCP router and DNS options; a fixed-size ARP cache and IPv4 longest-prefix route table; static/DHCP configuration validation and a caller-driven DHCP DISCOVER/OFFER/REQUEST/ACK/NAK state machine with bounded exponential retransmission, timeout failure, lease-duration validation, clean restart after a matching NAK, and a UDP receive-handler adapter for network-stack integration; IPv4 Ethernet transmit and ARP request paths; ARP/IPv4 receive dispatch; and a synchronous software loopback test device. Host-side regression tests cover bounds, checksums, malformed packets, routing, and the loopback path. No physical Ethernet adapter driver is registered, so this is not a connectivity implementation.

- Network-device abstraction and supported Ethernet adapter driver(s).
- Wi-Fi support only for explicitly supported chipsets and firmware with legal redistribution.
- Ethernet framing, ARP, IPv4, ICMP, UDP, TCP, DHCP, DNS, routing, and socket API.
- Network configuration and diagnostics in Settings.
- Verified connectivity tests; secure protocols for applications that communicate over the network.

### Applications and software management
- Stable application ABI/runtime, executable loader, process launch/exit, argument/environment handling, and application lifecycle.
- Working terminal/shell, file manager, text editor, calculator, settings, system monitor, and diagnostics.
- Package format and package manager with install, update, remove, dependency/version handling, signature verification, and rollback behavior.
- Applications must perform real operations through OS services rather than display-only mock interfaces.

### Users, security and reliability
- User accounts, login/session management, password handling using suitable password hashing, and recovery policy.
- File/process permissions and access checks enforced by the kernel/services, not just UI.
- Process and memory isolation, safe syscall validation, and secure defaults.
- Input validation, bounds checking, filesystem consistency checks, and robust error paths.
- Security review and regression tests before release.

### Installer, updates, recovery and system management
- Installer boot environment, disk/partition selection, clear data-loss warnings, explicit confirmation, installation validation, and failure recovery.
- Boot configuration setup for supported BIOS/UEFI systems.
- Safe system updates with integrity/authenticity verification and recovery/rollback strategy.
- Rescue/recovery environment, backup/restore strategy, persistent logs, and diagnostics.
- Clean shutdown/reboot and supported power-management behavior.
- Clear installation, upgrade, recovery, and troubleshooting documentation.

## Unified acceptance gate

Do not call EDITEK OS complete or publish a final release until all of the following are demonstrated on the documented target configuration:

1. BIOS and UEFI boot tests pass where claimed.
2. Desktop input, window management, keyboard focus, and all included applications work in interactive tests.
3. Files can be created, edited, copied, moved, renamed, deleted, and reopened after a full reboot from persistent storage.
4. Multiple user applications run concurrently under the scheduler; process exit and fault isolation work.
5. Memory, exception, timer, and syscall tests pass, including negative/error-path tests.
6. Every advertised device driver is tested against its declared device or emulator.
7. Networking tests demonstrate address configuration, DNS, and real data transfer on supported adapters.
8. User permissions and process isolation are tested, including attempts to access unauthorized resources.
9. Package install/update/remove and failure recovery work.
10. Installer, update, backup/restore, and recovery paths are tested on disposable virtual disks before any physical-device claim.
11. Automated build, static checks, unit/integration tests, QEMU tests, and documented VirtualBox/manual tests pass.
12. Release notes list the exact supported hardware, known limitations, and verified features.

## Engineering and release policy

- Preserve #104 as the known bootable baseline; do not overwrite or mislabel it as the completed OS.
- Keep implementation changes reviewable and run targeted tests continuously. This is internal engineering discipline, not a user-facing staged release plan.
- Expand automated testing beyond the current boot-marker smoke test. Add feature-level tests for memory, interrupts, scheduler, filesystem persistence, applications, drivers, networking, permissions, installer, and recovery.
- A workflow passing means only that workflow's checks passed. Never infer desktop, storage, networking, or hardware functionality from a kernel build or boot marker.
- Do not ask the user to install an intermediate build as the final OS. Provide one consolidated release ISO only after the unified acceptance gate passes.
- Never claim support for hardware or features that have not actually been implemented and tested.
