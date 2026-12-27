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
- QEMU ATA PIO storage write, flush, and read test.
- Two-boot QEMU persistence test: the first boot writes data to a disposable virtual IDE disk; the second boot detects the GPT partition, mounts EDITEKFS, and verifies the data survived restart.
- VFS host-side regression tests.

The latest successful QEMU run is a storage/filesystem integration test. It does **not** prove general desktop usability or broad hardware compatibility.

### Implemented prototype functionality

- Limine-based x86-64 boot path.
- Framebuffer-based graphical desktop prototype.
- Basic polled keyboard and mouse input.
- Prototype desktop windows and Start menu.
- VFS operations and an EDITEKFS-backed persistent filesystem.
- ATA PIO storage path for the tested QEMU IDE configuration.
- Serial boot diagnostics.

### Not yet complete

- Production-quality window manager and fully interactive desktop applications.
- General process model, user-mode execution, scheduler, context switching, and syscall ABI.
- Complete USB/HID and broad hardware driver support.
- Network stack, supported network adapters, and Wi-Fi.
- User accounts, permissions, and process isolation.
- Package manager and signed application format.
- Safe installer, updater, recovery environment, and backup/restore.
- Comprehensive interactive VirtualBox and physical-hardware validation.

**Do not install this prototype on a primary computer or use it with important data.** Keep testing on disposable VirtualBox disks. A successful build or QEMU storage test must not be interpreted as completion of the operating system.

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
- QEMU for automated boot testing

Build the freestanding kernel ELF:

```sh
make
```

The output is `build/editek-kernel.elf`.

The GitHub Actions workflows build the bootable ISO and run QEMU tests. Download artifacts only from successful workflow runs, and use disposable virtual disks for all testing.

## Boot testing

The kernel uses the Limine boot protocol. Limine is a bootloader/protocol implementation, not an operating-system kernel. Its protocol header is vendored under `vendor/limine/` and retains its upstream 0BSD notice.

Use VirtualBox for development testing. Keep the VM's virtual disk separate from important files and do not install this prototype on a physical disk.

## Target hardware

Initial target: x86-64 PCs. BIOS and UEFI boot paths are included in the ISO, but support for individual PCs and devices is not guaranteed. Hardware compatibility will be claimed only after testing on the specific device or emulator.

## Security and licensing

Third-party components must be reviewed for license compatibility before inclusion. EDITEK-specific code will use a clearly documented project license. Do not use this prototype on production machines or important data.

See [docs/ROADMAP.md](docs/ROADMAP.md) for the unified completion requirements.
