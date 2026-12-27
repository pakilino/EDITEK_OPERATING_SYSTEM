# EDITEK OS engineering roadmap

This roadmap records implementation status, not aspirations. A feature is complete only after code, automated checks, and boot/runtime tests exist.

## Verified shell baseline
- [x] Independent freestanding x86-64 kernel build
- [x] Limine boot protocol and bootable BIOS/UEFI ISO generation
- [x] Framebuffer desktop, keyboard polling, PS/2 mouse cursor
- [x] Start menu and basic Files / Settings / About windows
- [x] RAM-backed file and folder operations (volatile; reboot clears data)

## Phase 6 — File system and storage
- [x] Fixed-capacity RAM VFS with create, rename, delete and text editing
- [ ] VFS path resolution, robust error reporting and directory iteration tests
- [x] Bounds-checked generic block-device request interface (host-tested; no disk driver registered)\n- [ ] Disk partition discovery
- [ ] Persistent filesystem and crash-safe writes
- [ ] ATA/AHCI and NVMe storage drivers
- [ ] USB mass-storage support

## Phase 7 — Settings and system services
- [ ] Persistent settings store
- [x] Session-only desktop theme, accent colour, mouse sensitivity and cursor visibility controls
- [x] Settings UI keyboard controls with immediate feedback
- [ ] Date/time, accessibility settings, configuration import/export and reset/recovery defaults

## Phase 8 — Memory, interrupts and multitasking
- [x] Physical-page allocator implementation (4 KiB pages, first 4 GiB, usable-memory filtering, allocation/free counters); compiled but not initialized at boot
- [ ] Runtime validation of physical allocator against Limine memory map
- [x] Isolated bootstrap heap allocator (aligned allocations, splitting, freeing and coalescing); host-unit-tested, not initialized at boot
- [x] Isolated GDT code/data and 64-bit TSS descriptor construction; hosted unit-tested, not loaded by the CPU
- [x] IDT gate-table builder and 32 CPU-exception entry stubs; descriptor construction host-tested and assembly compiled, not loaded at boot
- [x] Prepare aligned kernel, double-fault, NMI and machine-check stacks; configure TSS RSP0/IST1-IST3 and IDT IST routing (host-tested helpers; tables not loaded)
- [x] Compile-time validation of the assembly/C exception-frame offsets and size
- [ ] Activate GDTR/TR and IDTR, validate exception-frame/stack alignment in the VM, and exercise controlled exception reporting
- [ ] Virtual memory mapping and PMM-backed kernel heap
- [ ] APIC timer and preemptive scheduler
- [ ] Process/thread model, user mode and system-call ABI
- [ ] IPC, synchronization primitives and SMP safety

## Phase 9 — Hardware
- [ ] PCI/PCIe enumeration
- [ ] ACPI discovery and power management
- [ ] USB xHCI/EHCI host controllers and USB HID
- [ ] Graphics acceleration and broader display drivers
- [ ] Audio, Wi-Fi and supported Ethernet drivers

## Phase 10 — Networking
- [x] IPv4 Ethernet-frame parser and Internet checksum validation (host-tested; no NIC driver or packet I/O)\n- [ ] Ethernet device framework and drivers
- [ ] ARP, ICMP, UDP/TCP transport and complete socket stack (IPv4 parser only so far)
- [ ] DHCP, DNS and socket API
- [ ] TLS-capable network services and certificate validation

## Phase 11 — Applications
- [ ] User-space executable format and loader
- [ ] Stable application ABI and system-call library
- [ ] Window manager/compositor and multi-window interaction
- [x] Static application registry for Files, Settings, About, Terminal, Text Editor and System Monitor (registry only; three new apps are not yet runnable)\n- [ ] Functional text editor, terminal, settings, file manager and system monitor
- [ ] Application packaging and installation

## Phase 12 — Security, installation and release
- [ ] User/kernel privilege isolation and memory protection
- [ ] Secure boot strategy, update signing and rollback
- [ ] Installer, disk partitioning and recovery environment
- [x] Hosted tests for block bounds, IPv4 parsing/checksum, app registry and defensive memory/string helpers\n- [ ] Automated kernel/VFS/device/network integration tests
- [ ] QEMU and physical hardware test matrix
- [ ] Security review, performance baseline and release criteria

## Current limitations

EDITEK OS remains an experimental kernel and graphical-shell prototype. The current ISO is not a general-purpose or production-ready operating system. The RAM filesystem is volatile. The physical allocator and bootstrap heap are compiled but not initialized at boot. GDT/TSS and IDT structures, dedicated exception stacks, and exception stubs are prepared but are not loaded or activated at boot; the heap currently uses a fixed static arena and is not backed by virtual memory or physical pages. Process isolation and a scheduler are not implemented. Disk, USB, networking, user mode, and application execution are not yet implemented.
