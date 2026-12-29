# EDITEK OS — Unified Completion Specification

EDITEK OS is an independent x86-64 operating system intended to provide a usable graphical desktop on a clearly documented set of supported PCs and virtual machines.

This is one integrated product target, not a sequence of user-facing stages. Work may require multiple engineering commits and automated test runs, but experimental intermediate builds are not to be presented as finished releases. The final release is accepted only when the complete acceptance requirements below pass together.

## Current baseline and honest status

Build #104 is the current bootable development baseline. It has a Limine boot path, a framebuffer desktop prototype, basic polled keyboard/mouse input, prototype desktop windows, a small volatile RAM-only VFS, a physical page-frame allocator, early exception/IDT groundwork, and serial boot diagnostics.

The default branch has advanced beyond that baseline. It includes an ATA PIO block-device path, GPT/MBR partition discovery, EDITEKFS v2 with checksums and bounded extents, VFS storage attachment, a guarded v1-to-v2 migration flow, process/thread and syscall foundations, and host-side regression tests. The desktop has a native window-manager core integrated with the framebuffer shell for Files, Settings, About, Diagnostics, and Installer, including focus/z-order, hit-testing, move/resize, minimize, maximize/restore, and close. The Files application can launch native EDITEKX1 v1 executables and a limited static ELF64 compatibility subset. EDITEKP1 packages can be built with the host edipack tool, validated and installed under /APPLICATIONS, imported from mounted FAT32 root directories with F7, opened through the A shortcut, and uninstalled with U plus Enter confirmation. The FAT32 reader is read-only and currently supports 8.3 root entries only. These are development foundations, not a finished application ecosystem: there is no dynamic linking, signed publisher verification, package update/rollback, per-app capability enforcement, or Windows PE/.exe compatibility. Broad hardware coverage, USB mass storage/hot-plug, networking, user/account security, application-state isolation, and a complete fresh-install/update/recovery experience remain major gaps. The ring-3 runtime self-test is compiled into the kernel but is not executed by CI. GitHub Actions runs host-side tests, builds the kernel, creates the BIOS/UEFI ISO, generates a SHA-256 sidecar, and uploads the artifacts; it must not boot or test generated ISOs. ISO testing is reserved for the owner’s later manual testing. A successful compile or host-side test proves only that the listed checks passed, not full OS usability or hardware compatibility.

Keep #104 unchanged as the known bootable baseline while completing the product.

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
11. Automated build, static checks, and host-side unit/integration tests pass. CI builds and uploads the ISO artifact only; it must not boot or test generated ISOs. ISO testing is reserved for the owner’s later manual testing.
12. Release notes list the exact supported hardware, known limitations, and verified features.

## Engineering and release policy

- Preserve #104 as the known bootable baseline; do not overwrite or mislabel it as the completed OS.
- Keep implementation changes reviewable and run targeted tests continuously. This is internal engineering discipline, not a user-facing staged release plan.
- Expand host-side automated testing for memory, interrupts, scheduler, filesystem, application services, drivers, networking, permissions, installer, and recovery. Do not boot generated ISO files in CI; the owner will perform ISO testing manually later.
- A workflow passing means only that workflow's checks passed. Never infer desktop, storage, networking, or hardware functionality from a kernel build or boot marker.
- Do not ask the user to install an intermediate build as the final OS. Provide one consolidated release ISO only after the unified acceptance gate passes.
- Never claim support for hardware or features that have not actually been implemented and tested.
