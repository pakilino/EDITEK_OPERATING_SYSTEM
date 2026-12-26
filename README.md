# EDITEK OS

**An independent, lightweight 64-bit operating-system project.**

EDITEK OS is being developed as a new operating system with its own kernel, system services, drivers, and desktop environment. It is not a Linux distribution, a Windows derivative, or a repackaged BSD system.

## Current milestone: Kernel bring-up

The initial source tree contains a freestanding x86-64 kernel entry point, Limine boot-protocol requests, a framebuffer initialization test, a linker script, and a reproducible Clang/LLVM build.

At this stage this is **an early kernel prototype, not a usable desktop operating system**. Storage, multitasking, drivers, networking, security boundaries, and the graphical desktop are future milestones.

## Design goals

- Independent x86-64 kernel written in C and assembly where needed.
- UEFI-first boot on compatible PCs.
- Minimal base system; no bundled promotional software or unnecessary services.
- Modular hardware drivers and system services.
- Windows 11-inspired original desktop design, without copying Microsoft's code or assets.
- Reproducible builds and automated checks.

## Build prerequisites

- Clang/LLVM with LLD
- GNU Make
- Git

On Debian/Ubuntu, install the tools with:

```sh
sudo apt update
sudo apt install clang lld llvm make git
```

Build the freestanding kernel ELF:

```sh
make
```

The output is `build/editek-kernel.elf`.

## Boot testing

The kernel uses the Limine boot protocol. Limine is a bootloader/protocol implementation, not an operating-system kernel. Its protocol header is vendored under `vendor/limine/` and retains its upstream 0BSD notice.

A bootable ISO and QEMU smoke-test workflow will be added after the initial kernel build is validated.

## Target hardware

Initial target: x86-64 PCs with UEFI firmware. Hardware compatibility will be added and tested incrementally; a Windows 10/11 machine is not automatically guaranteed to have every device supported.

## Security and licensing

Third-party components must be reviewed for license compatibility before inclusion. EDITEK-specific code will use a clearly documented project license. Do not use this prototype on production machines or important data.

See [ROADMAP.md](docs/ROADMAP.md).
