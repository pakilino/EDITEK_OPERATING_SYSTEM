# EDITEK OS

**An independent, lightweight 64-bit operating-system project.**

EDITEK OS is being developed as a new operating system with its own kernel, system services, drivers, and desktop environment. It is not a Linux distribution, Windows derivative, or repackaged BSD system.

## Current status

The repository contains a freestanding x86-64 kernel, Limine boot protocol integration, a framebuffer desktop shell, polling-based PS/2 input, a RAM-backed file manager, isolated memory/interrupt foundations, a bounds-checked block-device API, an IPv4 frame parser, defensive utility functions, and a built-in application registry.

**This remains an experimental prototype, not a complete or production-ready operating system.** The filesystem is volatile; no persistent disk, USB, live network interface, TCP/UDP socket stack, activated interrupt architecture, virtual memory, scheduler, user-mode isolation, executable loader, or fully interactive application suite is available yet. The newly added platform modules are tested foundations, not completed hardware-backed features.

## Design goals

- Independent x86-64 kernel written in C and assembly where needed.
- UEFI-first boot on compatible PCs, with BIOS boot support in development images.
- Minimal base system without promotional software or unnecessary services.
- Modular hardware drivers and system services.
- Original Windows 11-inspired desktop design.
- Reproducible builds, automated checks, and documented hardware support.

## Build prerequisites

- Clang/LLVM with LLD
- GNU Make
- Git

On Debian/Ubuntu:

```sh
sudo apt update
sudo apt install clang lld llvm make git
make
```

The kernel ELF is written to `build/editek-kernel.elf`. The GitHub Actions workflow builds the bootable ISO and publishes it as an artifact.

## Boot testing

The kernel uses the Limine boot protocol. Limine is a bootloader/protocol implementation, not an operating-system kernel. Its protocol header is vendored under `vendor/limine/` and retains its upstream 0BSD notice.

Use a disposable virtual machine for development builds. Do not install this prototype on a computer containing important data.

## Target hardware

Initial target: x86-64 PCs. Hardware compatibility is not guaranteed merely because a computer runs Windows 10/11; each storage controller, GPU, USB controller, network adapter, and firmware configuration requires driver support and testing.

## Security and licensing

Third-party components must be reviewed for license compatibility before inclusion. EDITEK-specific code will use a clearly documented project license. Do not use this prototype for production workloads or important data.

See [ROADMAP.md](docs/ROADMAP.md) for implementation status.
