# EDITEK OS

**An independent, lightweight 64-bit operating-system project.**

EDITEK OS is a new x86-64 operating-system project with its own freestanding kernel and original desktop environment. It is not a Linux distribution, Windows derivative, or repackaged BSD system.

## Current development status

EDITEK OS remains an experimental operating-system prototype, not a finished or generally usable desktop operating system.

### Verified in automated tests

- Limine-based BIOS/UEFI bootable ISO creation.
- Freestanding x86-64 kernel build and ELF validation.
- Physical page-frame allocator initialization and CPUID discovery for x87, FXSAVE/FXRSTOR, SSE, SSE2, XSAVE, and AVX capabilities.
- Block-device boundary and error-path tests.
- EDITEKFS on-disk filesystem unit tests.
- GPT/partition bounds tests.
- QEMU ATA PIO storage write, flush, and read test.
- Two-boot QEMU persistence test: the first boot writes data to a disposable virtual IDE disk; the second boot detects the GPT partition, mounts EDITEKFS, and verifies the data survived restart.
- VFS host-side regression tests.
- A caller-owned network-device descriptor/registry API with validated MAC/MTU configuration and bounded Ethernet send/receive callbacks, plus a route/ARP-cache-backed IPv4 Ethernet transmit path, ARP request path, and validated ARP/IPv4 and ICMP/UDP/TCP receive dispatch, plus a bounded UDP port-binding and dispatch table, and a synchronous software loopback test device, plus a fixed-size IPv4 longest-prefix route table and static/DHCP configuration validation and bounded DHCP OFFER/ACK parsing and a DHCP DISCOVER/OFFER/REQUEST/ACK client state machine, and DNS A-response parsing with compression-pointer bounds checks, plus host-side Ethernet II, ARP, IPv4, ICMPv4, UDP, and TCP parser/checksum tests. This is network-stack groundwork, not a hardware driver or connectivity claim.

The automated QEMU integration now also creates an EDITEKFS disk, installs a native
`.EDP` package, launches its `.EDX` executable in user mode, verifies syscall
output and process exit, exercises cooperative exit requests, uninstalls the
package, and repeats the checks after a second boot. The same QEMU test places a native Notepad `.EDP` package on a separate
FAT32 disk and imports it through the Applications manager. It launches Notepad
through that manager, injects keyboard input to type and save a note, restarts
the app, verifies that it loads the saved note and copies it to the clipboard,
then closes it through its window-close event. Uninstall removes the package
but preserves the app's private note. A second QEMU boot confirms the note
survived reboot and repeats the import/save/load/close/uninstall checks.
SDK applications remain compiled without FPU/SIMD instructions until
end-to-end kernel/QEMU SIMD scheduling tests and toolchain flags are enabled. These checks validate the tested virtual IDE and
window path; they do **not** prove general desktop usability or broad hardware
compatibility.

### Implemented prototype functionality

- Independent x86-64 kernel written in C and assembly, booted through Limine.
- Physical and virtual memory management, address spaces, process/thread lifecycle,
  scheduling, context switching, and a ring-3 syscall ABI.
- VFS, EDITEKFS, GPT partition handling, and an ATA PIO path tested with QEMU IDE.
- Native EDITEKX1 `.EDX` executable images and installable `.EDP` application packages.
- SDK, package creation/conversion tools, application installation and removal, plus reusable native SDK button, checkbox, single-line text-input, radio-group and slider keyboard navigation (arrows plus Home/End), and Tab/Shift+Tab focus-traversal controls with keyboard interaction, pointer-driven focus assignment, and explicit focus clearing.

- Prototype desktop with windows, Start menu, Files, Settings (including selectable desktop wallpapers saved to EDITEKFS when a persistent disk is mounted), Applications manager,
  Task Manager, and a native multiline Notepad sample.
- Process-scoped file operations, windows/events, and shared clipboard syscalls.
- Serial boot diagnostics and automated QEMU selftests.

### Not yet complete

- Production-hardening of the window manager, desktop applications, and system services.
- Broader device drivers, including USB/HID, audio, NVMe/AHCI, and tested physical hardware.
- Network stack, supported Ethernet adapters, and Wi-Fi.
- Mature user accounts, authentication, granular permissions, application sandboxing,
  and signed package/update trust.
- Production installer, secure update/rollback, recovery environment, and backup/restore.
- FXSAVE/FXRSTOR x87/MMX/SSE state preservation across scheduler context switches; SDK applications remain integer-only until end-to-end SIMD scheduling tests and toolchain flags are enabled.
- Power management, sleep/resume, crash recovery, and comprehensive compatibility testing.
- Interactive VirtualBox and physical-hardware validation by the project owner.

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

The build workflow compiles the kernel, creates the bootable ISO, and publishes build artifacts. It does not boot or test the ISO; the project owner will perform ISO testing separately using disposable virtual disks.

## Boot testing

The kernel uses the Limine boot protocol. Limine is a bootloader/protocol implementation, not an operating-system kernel. Its protocol header is vendored under `vendor/limine/` and retains its upstream 0BSD notice.

Use VirtualBox for development testing. Keep the VM's virtual disk separate from important files and do not install this prototype on a physical disk.

## Target hardware

Initial target: x86-64 PCs. BIOS and UEFI boot paths are included in the ISO, but support for individual PCs and devices is not guaranteed. Hardware compatibility will be claimed only after testing on the specific device or emulator.

## Security and licensing

Third-party components must be reviewed for license compatibility before inclusion. EDITEK-specific code will use a clearly documented project license. Do not use this prototype on production machines or important data.

See [docs/NETWORKING.md](docs/NETWORKING.md) for the current network-protocol foundation and [docs/ROADMAP.md](docs/ROADMAP.md) for the unified completion requirements.
