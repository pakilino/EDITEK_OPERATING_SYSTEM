# EDITEK OS MVP hardware profile

This document defines the hardware profile the current MVP is being prepared for. It is a support target, not a claim that the listed devices have already been validated on physical machines.

## Required platform

- x86-64 processor with long-mode support.
- Firmware that can launch the Limine BIOS or UEFI boot path.
- A firmware-provided framebuffer supported by the Limine boot protocol.
- The Limine menu provides a normal entry and a Safe Mode entry (`editek.safe=1`) that skips AHCI initialization and leaves the legacy ATA PIO path available for troubleshooting.
- Storage devices must expose 512-byte logical sectors; native 4Kn logical-sector devices are rejected by the current drivers.
- AHCI disks must advertise ATA DMA capability; the AHCI block driver does not fall back to PIO for a device that lacks DMA support.
- At least one supported storage path:
  - SATA controller operating in AHCI mode, using the EDITEK AHCI DMA block driver; or
  - an ATA-compatible controller supported by the existing PIO driver.
- A PS/2-compatible keyboard and, for pointer operation, a PS/2-compatible mouse. Some firmware may provide legacy PS/2 emulation for USB input devices; this behavior varies and is not guaranteed.

## Storage and filesystem scope

- GPT and primary MBR partition discovery with bounds checks.
- ATA PIO and AHCI SATA disk block devices.
- EDITEKFS is the writable native filesystem used by the installer and Files application.
- FAT32 is currently used as a bounded package-source/import format; its limited write and allocation primitives are not yet a general-purpose FAT32 mount.
- Disk discovery, filesystem host tests, and ISO creation run in CI. The ISO is not booted or hardware-tested by CI.

## Not supported by the current MVP driver set

- NVMe-only storage.
- USB mass-storage devices.
- Native USB HID keyboard and mouse controllers; PS/2 compatibility/emulation may be required.
- Wi-Fi, Ethernet networking, audio devices, and vendor-specific GPU acceleration.
- A universal compatibility guarantee across all PC models.
- Secure Boot validation.
- ACPI shutdown/reboot controls; use the PC's physical power controls to turn the machine off until OS power management is implemented.

## Manual validation boundary

The installer formats the selected target partition as EDITEKFS. Do not select a partition containing data you need; use a disposable test partition or disk for installer checks. The current installer work does not yet provide a complete BIOS/UEFI bootloader installation and recovery workflow.

The owner will perform the eventual physical-PC ISO test. A successful CI run proves that host regression tests passed and that the kernel and bootable ISO artifacts were built; it does not prove that firmware handoff, framebuffer setup, keyboard/mouse input, AHCI DMA, or disk writes work on a particular machine.

When selecting a test PC, prefer a machine with a documented SATA AHCI controller and legacy PS/2 input compatibility. If the machine has NVMe-only storage or no usable PS/2 input path, the current MVP may boot but will not yet provide the required disk or input functionality.
