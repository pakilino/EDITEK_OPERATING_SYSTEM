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
- Host-side ATA PIO storage logic and EDITEKFS persistence regression tests.
- VFS host-side regression tests.

CI is build-only: it runs host-side regression tests, compiles and validates the kernel, creates the BIOS/UEFI ISO, and uploads the artifact. It does not boot or test generated ISOs. ISO testing is reserved for the owner’s later manual testing.

### Implemented prototype functionality

- Limine-based x86-64 boot path.
- Framebuffer-based graphical desktop prototype.
- Basic polled keyboard and mouse input.
- Native window-manager core integrated into the framebuffer desktop: window focus/z-order, hit testing, move/resize, minimize, maximize/restore, and close.
- Prototype Start menu and built-in Files, Settings, About, Diagnostics, and Installer windows.
- VFS operations and an EDITEKFS-backed persistent filesystem.
- ATA PIO storage path for the tested QEMU IDE configuration.
- Serial boot diagnostics.

### Not yet complete

- Fully interactive desktop applications, per-process window isolation, and a production-ready desktop experience.
- General process model, user-mode execution, scheduler, context switching, and syscall ABI.
- Complete USB/HID and broad hardware driver support.
- Network stack, supported network adapters, and Wi-Fi.
- User accounts, permissions, and process isolation.
- Package manager and signed application format.
- Safe installer, updater, recovery environment, and backup/restore.
- Owner-led interactive VirtualBox and physical-hardware validation at a later stage.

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

The GitHub Actions workflow runs host-side checks, builds the bootable ISO, and uploads the artifact. It does not boot or test the ISO. Download artifacts only from successful workflow runs; ISO testing is reserved for the owner.

## Boot testing

The kernel uses the Limine boot protocol. Limine is a bootloader/protocol implementation, not an operating-system kernel. Its protocol header is vendored under `vendor/limine/` and retains its upstream 0BSD notice.

Use VirtualBox for development testing. Keep the VM's virtual disk separate from important files and do not install this prototype on a physical disk.

## Target hardware

Initial target: x86-64 PCs. BIOS and UEFI boot paths are included in the ISO, but support for individual PCs and devices is not guaranteed. Hardware compatibility will be claimed only after testing on the specific device or emulator.

## Security and licensing

Third-party components must be reviewed for license compatibility before inclusion. EDITEK-specific code will use a clearly documented project license. Do not use this prototype on production machines or important data.

See [docs/ROADMAP.md](docs/ROADMAP.md) for the unified completion requirements.
