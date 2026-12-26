# EDITEK OS roadmap

## Milestone 0 — Kernel bring-up
- [x] Establish independent x86-64 kernel source tree
- [x] Add Limine protocol request definitions
- [x] Add freestanding Clang/LLD build
- [x] Add framebuffer initialization smoke test
- [ ] Validate CI build and ELF layout
- [ ] Boot under QEMU/UEFI

## Milestone 1 — CPU and memory foundations
- [ ] GDT and IDT setup
- [ ] Exception and interrupt handlers
- [ ] Physical memory manager from firmware memory map
- [ ] Virtual memory manager and page allocator
- [ ] Kernel heap allocator
- [ ] Timer and basic scheduler

## Milestone 2 — Core operating-system services
- [ ] Kernel/user privilege separation
- [ ] System-call interface
- [ ] Process and thread model
- [ ] Inter-process communication
- [ ] VFS interface and initial RAM filesystem
- [ ] Block-device interface

## Milestone 3 — PC hardware
- [ ] PCI/PCIe enumeration
- [ ] NVMe and AHCI storage drivers
- [ ] USB host controller and HID input
- [ ] ACPI power and device discovery
- [ ] Ethernet driver framework
- [ ] Audio and Wi-Fi driver strategy

## Milestone 4 — User experience
- [ ] Graphics abstraction and compositor
- [ ] Window manager
- [ ] EDITEK desktop, taskbar, and Start menu
- [ ] File manager and settings
- [ ] Application/runtime model

## Milestone 5 — Install and release
- [ ] UEFI bootable installer
- [ ] Disk partitioning and installation
- [ ] Recovery environment
- [ ] Update and package mechanisms
- [ ] Security review and hardware test matrix
- [ ] Alpha and stable release criteria

A roadmap checkbox is only marked complete when implementation and tests exist. The current repository is an early kernel prototype, not yet a functional general-purpose operating system.
