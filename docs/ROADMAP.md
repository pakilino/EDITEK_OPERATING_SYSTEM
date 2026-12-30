# EDITEK OS — Unified Completion Specification

EDITEK OS is an independent x86-64 operating system intended to provide a usable graphical desktop on a clearly documented set of supported PCs and virtual machines.

This is one integrated product target, not a sequence of user-facing stages. Work may require multiple engineering commits and automated test runs, but experimental intermediate builds are not to be presented as finished releases. The final release is accepted only when the complete acceptance requirements below pass together.

## Current baseline and honest status

Build #104 remains preserved as a historical bootable baseline. The current mainline has advanced substantially: it includes the Limine BIOS/UEFI path, framebuffer desktop and native window manager, process-owned windows with keyboard/mouse events and modifier state, process/thread and syscall foundations, EDITEKFS-backed VFS storage, FAT32 package import, EDITEKX1 executables, EDITEKP1 packages, and a native SDK with per-application private file read/write/delete/list calls, a Task Manager process overview with confirmed cooperative stop requests, and a heap-backed Notepad with system clipboard support. The latest build-only mainline ISO is workflow #1801; it has not been boot-tested.

The current development branch has advanced beyond that baseline. It includes ATA PIO and AHCI SATA DMA block-device paths, GPT/MBR partition discovery, an EDITEKFS on-disk filesystem with checksums and bounded extents, VFS storage attachment, a read-only FAT32 package-source reader with validated ASCII long filenames and bounded nested-directory traversal, a native EDITEKX1 executable format and EDITEKP1 package builder/validator, VFS-backed package installation and uninstall, Files-based FAT32 package import, installed-application navigation and launch, and guarded uninstall that preserves unrelated files. Kernel foundations include process/thread lifecycle, validated syscall dispatch, user-mode executable loading, cooperative yield, a native window-manager core plus process-owned user-window create/draw/present/close and focused keyboard make/break events with modifier state, mouse input-event polling, title-bar dragging, and bounded window resizing, and a Files app with create, edit, rename, delete, file copy, recursive folder copy, cut/move, and paste operations, and host-side regression suites across these subsystems. Native package manifests now grant a narrow set of process capabilities (window, private-file read, private-file write, clipboard read, clipboard write) with default-deny behavior; the kernel applies validated grants at process creation and enforces them at syscall boundaries. The Files app protects installed package manifests from ordinary edit, rename, and delete operations. There is not yet a graphical permission-confirmation prompt. CI runs host-side tests, builds and validates the freestanding kernel, creates the BIOS/UEFI ISO, generates a SHA-256 checksum, and uploads the artifacts; it must not boot or test generated ISO files. ISO testing is reserved for the owner’s later manual testing. This remains an experimental OS: the current launcher supports a documented static x86-64 executable subset, package checksums detect corruption but do not authenticate publishers, FAT32 package discovery is bounded to 64 directories and 64 entries per directory, and the desktop/application experience is not production-ready. Major remaining work includes USB HID and USB mass-storage drivers, NVMe support, broader display-driver support, networking, complete user/account security and broader capability enforcement, interactive package permission prompts, process/account security hardening, richer SDK/widget support, package signatures/update/dependency/rollback services, a complete installer and recovery system, and owner-led interactive validation. Passing host tests and an ISO build does not prove general usability or hardware compatibility.

Keep #104 unchanged as the known bootable baseline while completing the product.

See [MVP_HARDWARE.md](MVP_HARDWARE.md) for the current supported physical-PC target and known hardware exclusions.
See [FILES.md](FILES.md) for the Files application keyboard controls and current limits.

## MVP candidate status on the feature branch

The current MVP implementation target includes:

- Limine BIOS and UEFI boot paths, a normal boot entry, and an AHCI-safe boot entry.
- Framebuffer desktop and the existing PS/2 keyboard/mouse input path.
- ATA PIO and AHCI SATA DMA block devices, with GPT/MBR partition discovery.
- EDITEKFS writable storage and Files app create/edit/rename/delete/copy/move operations, including recursive folder copy.
- FAT32 package-source scanning/import and native EDITEK application packages.

The existing GitHub Actions workflow runs host regression tests and produces BIOS/UEFI ISO artifacts. **The MVP is not physically validated yet.** The owner must test the ISO on a supported PC; CI does not boot or test the ISO. USB HID, USB mass storage, NVMe, ACPI shutdown/reboot controls, and a complete installed-disk bootloader/recovery flow remain outside this MVP hardware profile.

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


## MVP storage implementation status

- AHCI support discovers the PCI controller, enables MMIO decoding, maps the ABAR uncached, performs BIOS/OS ownership handoff when advertised, resets the HBA, enables AHCI mode, and identifies active SATA links. The kernel now prepares per-port command-list, received-FIS, command-table, and bounce-buffer DMA pages; enables PCI bus mastering only after allocation; issues IDENTIFY; and registers detected SATA disks through the block-device interface. Read/write paths use DMA EXT commands with LBA28 fallback, bounded 8-sector transfers, serialized per-port requests, and cache-flush commands. DMA allocations stay below 4 GiB on controllers without 64-bit DMA support.
- Host regression tests cover controller capabilities, SATA port signatures, LBA28/LBA48 register FIS encoding, PRDT encoding, PCI command-register enablement, and bounded physical-page allocation. **Physical hardware I/O is not yet validated**: controller-specific timing and complete staggered spin-up sequencing (the SUD request is issued, but startup timing is not hardware-validated), error recovery, hotplug, interrupt-driven completion, NCQ, and broad device compatibility remain outstanding. Do not claim universal SATA compatibility until the owner validates supported controllers and disks manually.
- ATA PIO and an AHCI SATA DMA block driver are implemented on this feature branch. AHCI hardware I/O remains unvalidated; treat it as experimental until owner-led physical testing confirms supported controllers and disks. Do not claim universal SATA support.
