# EDITEK OS

**An independent, lightweight 64-bit operating-system project.**

EDITEK OS is a new x86-64 operating-system project with its own freestanding kernel and original desktop environment. It is not a Linux distribution, Windows derivative, or repackaged BSD system.

## Current development status

EDITEK OS remains an experimental operating-system prototype, not a finished or generally usable desktop operating system.

### Verified in automated tests

- Limine-based BIOS/UEFI bootable ISO creation.
- Freestanding x86-64 kernel build and ELF validation.
- Physical page-frame allocator initialization.
- Block-device boundary and error-path tests.
- EDITEKFS on-disk filesystem unit tests.
- GPT/partition bounds tests.
- FAT32 geometry, cluster-chain, active-FAT, writable create/read/write/rename/delete, multi-slot printable-ASCII long-filename, and cross-volume copy/move regression tests.
- EDITEKP1 package validation, install/uninstall, and FAT32 package-import tests.
- Native SDK Hello ELF-to-EDX-to-EDP build and format validation.
- Freestanding SDK C subset with standard allocation wrappers (`malloc`, `free`, `calloc`, `realloc`), integer helpers (`abs`, `atoi`), and common string/memory functions; full ISO C and POSIX compatibility are not claimed.
- Host-side ATA PIO and AHCI SATA DMA storage tests, including an AHCI block-device-to-partition-to-FAT32 persistence/remount test and timeout/fail-closed DMA ownership cases.
- ACPI FADT/DSDT discovery, static AML `_S5_` extraction, bounded SCI-enable, PM1 soft-off request, and safe-fallback host tests.
- UEFI installer transaction tests covering fallback-loader preservation and injected write failures/rollback.
- VFS host-side regression tests.

CI is build-only: it runs host-side regression tests, compiles and validates the kernel, creates the BIOS/UEFI ISO, and uploads the artifact. It does not boot or test generated ISOs. ISO testing is reserved for the owner’s later manual testing.

### Implemented prototype functionality

- Limine-based x86-64 boot path.
- Framebuffer-based graphical desktop prototype.
- Basic polled keyboard and mouse input.
- Native window-manager core integrated into the framebuffer desktop: window focus/z-order, hit testing, move/resize, minimize, maximize/restore, and close.
- Process-owned native application windows: user processes can create bounded off-screen surfaces, draw filled rectangles and compact text, present them to the framebuffer compositor, and poll focused keyboard make/break, mouse, and close-request events; handles are owner-scoped and cleaned up on process exit. The SDK includes a basic US-layout ASCII helper using Shift/Ctrl/Caps Lock state. Pause/Break sequence decoding, configurable keyboard layouts, Unicode input, and mouse-wheel input remain incomplete. Title-bar dragging and bounded bottom-right resizing are supported; advanced resize controls remain incomplete.
- Native SDK includes a Window Demo package that exercises window creation, drawing, keyboard/mouse event polling, and close requests, plus a Notepad package with a heap-backed 512-byte editor, private-file save/load, and whole-note clipboard shortcuts.
- Built-in Task Manager (Ctrl+Shift+Esc) lists processes and supports confirmed cooperative stop requests; the kernel honors requests at the next syscall boundary.
- Prototype Start menu and built-in Files, Settings, About, Diagnostics, and Installer windows.
- Binary-safe VFS operations and EDITEKFS v2 persistent storage, including payload checksums, bounded file extents, recursive copy/move/delete, and v1-to-v2 copy migration.
- Writable FAT32 File Manager operations: create files/folders, edit printable-ASCII text up to 32 KiB, rename 8.3 and long-filename entries, delete files/empty folders, and copy/move files and folders between FAT32 volumes and EDITEKFS within documented limits.
- Native EDITEKX1 (.EDX) executables can be produced from the supported static ELF64 toolchain input and launched from Files; legacy static ELF64 files remain a compatibility path. EDITEKP1 (.EDP) packages have a host-side builder, kernel-side validation and VFS install/uninstall APIs, and a basic Files workflow: Enter installs an already-visible .EDP package, F7 imports .EDP files from mounted FAT32 root and nested directories using validated printable-ASCII long filenames; the .EDP suffix is matched case-insensitively. A opens installed applications, and U plus Enter confirms uninstall.
- Cooperative user-thread yield, validated syscall dispatch, process/thread lifecycle foundations, bounded per-process user heaps with `brk`/`sbrk` and an SDK `malloc`/`calloc`/`realloc`/`free` allocator, and sandboxed per-application file read/write/delete/list calls under `/HOME/<app-id>/`, with bounded filename validation, uninstall-retained private data, and manifest-granted capabilities for native windows and private-file access.
- Installer migration flow with separate source/destination selection and explicit confirmation.
- Writable FAT32 volume browser and file manager with validated printable-ASCII long filenames; F7 imports .EDP packages from mounted FAT32 volumes. FAT32-to-EDITEKFS folder transfers reject nested names longer than the EDITEKFS 24-character name limit; Unicode long filenames are not supported.
- Minimal native application SDK for process ID, diagnostic output, yield/exit, process-owned windows, and per-application private file read/write/delete/list; `make sdk-hello` builds a sample .EDX executable and .EDP package.
- Legacy ATA PIO storage plus an initial AHCI SATA DMA path integrated with partition scanning, FAT32, VFS, and disk flush. AHCI support is limited to the first AHCI 1.0 controller, active SATA-signature devices, 512-byte logical sectors, and serialized slot-zero commands; no NCQ, AHCI interrupts, ATAPI, NVMe, multi-controller, hot-plug, or advanced recovery is claimed. Serial boot diagnostics remain available.
- UEFI installer copies verified boot files to an existing writable FAT32 EFI System Partition without formatting or repartitioning, preserves an existing fallback loader, and installs the standard fallback path only when unused. It does not create firmware NVRAM boot variables; manual firmware boot-entry selection may be required.
- Shutdown flushes writable disks and attempts ACPI S5 when supported legacy PM1 metadata and a static `_S5_` package are available; bounded failure paths halt safely and instruct manual power-off. Actual firmware power-off and restart behavior remain hardware-unvalidated.

### Not yet complete

- Fully interactive desktop applications, per-process window isolation, and a production-ready desktop experience.
- Production-ready process lifecycle, robust preemptive scheduling, full syscall services, and independently isolated GUI application instances.
- Complete USB/HID and broad hardware driver support.
- Network stack, supported network adapters, and Wi-Fi.
- User accounts, complete permission/capability enforcement, and process isolation. Basic package-manifest grants now gate native windows and private-file read/write/list operations; this is not yet a complete security model. The current private-file API is a narrow per-package storage boundary, not a complete security model.
- Complete graphical package browser, package update/rollback, publisher signatures, full user/account security, dynamic linking, a complete `malloc`/free runtime, and Windows PE/`.exe` compatibility. The current launcher supports native EDITEKX1 and the documented static ELF64 compatibility subset; the SDK currently exposes a bounded `brk`/`sbrk` heap interface and the small syscall set documented in `docs/SDK.md`.
- Production-grade installer, updater, recovery environment, and backup/restore. The current UEFI installer is a guarded, non-formatting copy prototype for an existing FAT32 ESP; it does not repartition disks, create NVRAM entries, support Secure Boot, or provide BIOS installed-disk installation.
- Owner-led interactive VirtualBox and physical-hardware validation remains outstanding for the current development branch, including AHCI disk I/O/persistence, ACPI power-off/restart, UEFI installation, graphical File Manager interactions, and supported keyboard/mouse behavior. Build #2618 is the owner-confirmed working desktop recovery baseline; later generated ISOs are not assumed boot-tested.

**Do not install this prototype on a primary computer or use it with important data.** Keep testing on disposable VirtualBox disks. A successful build or host-side test must not be interpreted as completion of the operating system.

## Design goals

- Independent x86-64 kernel written in C and assembly where needed.
- BIOS and UEFI boot paths for compatible x86-64 PCs.
- Minimal base system without promotional software or unnecessary services.
- Modular hardware drivers and system services.
- Original Windows 11-inspired desktop design, without copying Microsoft's code or assets.
- Reproducible builds and automated feature-level tests.

## Build prerequisites

- Clang/LLVM with LLD
- GNU Make
- Git
- xorriso and the Limine host tools for ISO creation
- QEMU only if the owner independently chooses to perform later manual testing

Build the freestanding kernel ELF:

```sh
make
```

The output is `build/editek-kernel.elf`.

The GitHub Actions workflow runs host-side checks, builds the bootable ISO, and uploads the ISO/kernel artifact plus native Hello, Window Demo, and Notepad application artifacts. It does not boot or test the ISO. Download artifacts only from successful workflow runs; ISO testing is reserved for the owner.

## Boot testing

The kernel uses the Limine boot protocol. Limine is a bootloader/protocol implementation, not an operating-system kernel. Its protocol header is vendored under `vendor/limine/` and retains its upstream 0BSD notice.

Use VirtualBox for development testing. Keep the VM's virtual disk separate from important files and do not install this prototype on a physical disk.

## Target hardware

Initial target: x86-64 PCs. BIOS and UEFI boot paths are included in the ISO, but support for individual PCs and devices is not guaranteed. Hardware compatibility will be claimed only after testing on the specific device or emulator.

## Security and licensing

Third-party components must be reviewed for license compatibility before inclusion. EDITEK-specific code will use a clearly documented project license. Do not use this prototype on production machines or important data.

See [docs/MINIMAL_RELEASE.md](docs/MINIMAL_RELEASE.md) for the first real-PC MVP scope, [docs/FEATURE_STATUS.md](docs/FEATURE_STATUS.md) for the evidence-based feature matrix, and [docs/ROADMAP.md](docs/ROADMAP.md) for the long-term completion requirements.
