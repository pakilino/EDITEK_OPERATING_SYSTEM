# EDITEK installed-root volume v1

## Boot-time contract

The installed EDITEK system volume is identified by the project-reserved GPT
partition type GUID:

`7d454449-5445-4b4f-5345-445954454b01`

The GUID is stored in GPT's on-disk byte order and is shared with the
installer layout planner and writer. The kernel's partition scanner preserves
the GPT type GUID and recognizes this exact type through
`partition_is_editek_system_volume()`.

During startup the kernel now:

1. Enumerates supported ATA/SATA and AHCI block devices.
2. Scans each detected disk's partition table.
3. Identifies FAT32 volumes and EDITEKFS volumes.
4. Searches for the explicitly typed EDITEK system volume across all detected
   partitions.
5. Mounts that typed volume as the persistent EDITEK VFS root before any
   legacy EDITEKFS data volume.
6. If a typed root partition exists but is invalid or cannot be mounted, keeps
   the RAM filesystem active and reports the root mount failure. It does not
   silently substitute a different disk's EDITEKFS volume.
7. If no typed EDITEK root partition exists, preserves the existing live
   desktop behavior by trying a legacy EDITEKFS v2 volume.

This prevents an unrelated data partition found earlier in device enumeration
from shadowing the installed system volume.

## Current filesystem scope

The mounted volume currently uses EDITEKFS v2. It provides the existing
persistent node-based directory and file storage, including larger file data
extents. It is not yet a full general-purpose root filesystem: it has a fixed
node table, no permissions/ownership model, and no complete OS userland tree.

The Phase 1 boot payload still contains the kernel, UEFI boot application and
Limine configuration only. The kernel itself is loaded by Limine from the EFI
System Partition; this milestone mounts the installed system volume after
kernel startup. It does not yet copy all boot files or userland files to a
target disk.

## Safety and compatibility

- No disk is written during root-volume discovery or mount.
- No partitions are formatted, changed or repaired during startup.
- An invalid explicitly typed root volume causes a clear fallback to the
  in-memory filesystem, not to an unrelated persistent volume.
- Legacy EDITEKFS v2 data volumes remain available as a fallback only when no
  typed EDITEK root volume exists.
- Hardware testing is still required on the owner's machine. CI source checks
  and memory-backed tests do not prove physical-disk boot reliability.

## Remaining Phase 3 work

- Extend EDITEKFS into a practical installed system filesystem with enough
  metadata and file capacity for system components and applications.
- Define and package the installed system tree.
- Deploy and verify the kernel, UEFI bootloader and Limine config on the ESP.
- Add an installer transaction that binds disk identity and selected partition
  geometry to the explicit confirmation, then writes GPT and filesystems,
  deploys payloads, and handles interruption/recovery.
- Verify first boot from the target disk on owner-tested hardware.
