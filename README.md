# EDITEK OS

**An independent, lightweight 64-bit operating-system project.**

EDITEK OS is a new x86-64 operating-system project with its own freestanding kernel and original desktop environment. It is not a Linux distribution, Windows derivative, or repackaged BSD system.

## Current development status

The current bootable ISO reaches the graphical EDITEK desktop in VirtualBox and passes the project's QEMU boot smoke test. The kernel currently includes:

- Limine-based BIOS/UEFI boot.
- A 32-bit RGB framebuffer desktop with mouse and keyboard interaction.
- A basic Start menu, taskbar, and prototype Files, Settings, and About windows.
- A physical page-frame allocator (currently tracks physical memory up to 4 GiB).
- A volatile in-memory VFS; files are not preserved across reboots.
- Serial boot diagnostics.

The Stage 3 maintenance work has begun with a built-in boot-event log viewer. This is an early prototype: its log is held in RAM and is cleared at reboot. It is not a persistent system journal.

**EDITEK OS is still an experimental prototype. It is not ready for installation on a primary computer or use with important data.** Persistent disk storage, broad hardware support, multitasking, process isolation, networking, and a safe installer are not yet complete.

## Design goals

- Independent x86-64 kernel written in C and assembly where needed.
- BIOS and UEFI boot paths for compatible x86-64 PCs.
- Minimal base system without promotional software or unnecessary services.
- Modular hardware drivers and system services.
- Original Windows 11-inspired desktop design, without copying Microsoft's code or assets.
- Reproducible builds and automated boot checks.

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

The GitHub Actions workflows build the bootable ISO and run a QEMU boot smoke test. Download the ISO artifact from a successful EDITEK OS build workflow; do not use an artifact from a failed run.

## Boot testing

The kernel uses the Limine boot protocol. Limine is a bootloader/protocol implementation, not an operating-system kernel. Its protocol header is vendored under `vendor/limine/` and retains its upstream 0BSD notice.

Use VirtualBox for development testing. Keep the VM's virtual disk separate from important files and do not install this prototype on a physical disk.

## Target hardware

Initial target: x86-64 PCs. BIOS and UEFI boot paths are included in the ISO, but support for individual PCs and devices is not guaranteed. Hardware compatibility will be added and tested incrementally.

## Security and licensing

Third-party components must be reviewed for license compatibility before inclusion. EDITEK-specific code will use a clearly documented project license. Do not use this prototype on production machines or important data.

See [docs/ROADMAP.md](docs/ROADMAP.md) for the development plan.
