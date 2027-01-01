# EDITEK installer Phase 2: disk layout and filesystem preparation v1

## Proposed layout

| Region | Start | Size / end | Purpose |
|---|---:|---:|---|
| GPT metadata | LBA 0–33 | 34 sectors | Protective MBR, primary GPT header and 128-entry table |
| EFI System Partition | LBA 2048 | 512 MiB | FAT32; UEFI boot files |
| EDITEK system volume | immediately after ESP, 1 MiB aligned | Remaining usable sectors | EDITEKFS system volume |
| Backup GPT | final 33 sectors | 33 sectors | Backup entry table and header |

The planner supports 512-byte logical sectors, aligns partitions to 1 MiB,
requires at least 64 MiB for the system volume, and validates all boundaries
before any block-device write.

## Implemented Phase 2 components

- `editek_install_layout_plan`: read-only GPT layout calculation.
- `editek_install_gpt_write`: creates primary and backup GPT metadata,
  protective MBR, checksums and readback verification. It snapshots the
  previous metadata and best-effort restores it on write, flush or verification
  failures.
- `editek_fat32_format`: formats the ESP with FAT32, two FAT copies, FSInfo,
  backup boot records and root directory; activates the volume by writing the
  primary boot sector last.
- `editek_install_filesystems_prepare`: prepares the ESP and EDITEK system
  partition using FAT32 and the existing EDITEKFS starter-tree installer.
- Host-side sparse memory-disk tests cover layout, GPT writes/rollback,
  filesystem formatting/mounting, readback and injected failures.

## Safety boundary

These destructive operations are not connected to the interactive installer
or physical disks. They must not be used on a real disk until the installer
has a disk-identity-specific confirmation, revalidates the selected disk and
partition geometry immediately before writes, and presents an interrupted-
installation recovery path. GPT rollback restores partition-table metadata
only; it does not restore user data erased by filesystem formatting. Any
rollback failure must stop the installation and require recovery.

## What Phase 2 does not deliver

The current EDITEKFS v2 format is a small node-based filesystem with a starter
directory tree, not yet a complete general-purpose installed root filesystem.
The Phase 1 payload contains boot files only. The kernel's installed-root
mount/boot contract, complete root filesystem payload, payload extraction,
boot-entry setup and end-to-end installer transaction remain future work.
Consequently, Phase 2 engineering is not equivalent to a complete installer
or a bootable installation on an empty disk.
