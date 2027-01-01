# EDITEK installer Phase 2: disk layout v1

## Scope

Phase 2 defines a deterministic, read-only GPT layout plan for a selected
512-byte-sector disk. The planner does not open a block device, write sectors,
format filesystems, or alter a disk. It is safe to run during installer
discovery and preview.

## Proposed layout

| Region | Start | Size / end | Purpose |
|---|---:|---:|---|
| GPT metadata | LBA 0–33 | 34 sectors | Protective MBR, primary GPT header and 128-entry table |
| EFI System Partition | LBA 2048 | 512 MiB | FAT32; UEFI boot files |
| EDITEK system volume | immediately after ESP, 1 MiB aligned | Remaining usable sectors | Reserved EDITEK system-volume partition |
| Backup GPT | final 33 sectors | 33 sectors | Backup entry table and header |

Both partitions are aligned to 1 MiB. The planner requires at least 64 MiB
for the system volume, so the minimum disk is slightly larger than 576 MiB.
The ESP uses the standard EFI System Partition type GUID. The system volume
uses an EDITEK-reserved GPT type GUID.

## Important implementation boundary

This phase only computes and validates the proposed boundaries. It does not
write a protective MBR, GPT headers or entries; it does not generate unique
partition GUIDs; and it does not format either partition. The current kernel
has a partition scanner but no transactional GPT writer. Those capabilities
must be added and tested against memory-backed block devices before this
planner is connected to the installer's destructive confirmation path.

The EDITEK system filesystem format and mounted root-volume boot contract also
remain to be finalized. The current install payload is boot files only and
does not contain a complete root filesystem. Therefore this phase does not
make the installer capable of installing a complete OS onto an empty disk.

## Safety requirements for the next implementation step

- Keep disk discovery and preview strictly read-only.
- Require an explicit, disk-identity-specific confirmation before any write.
- Re-read and validate the selected disk geometry immediately before writing.
- Refuse unsupported sector sizes, read-only devices, missing flush support,
  arithmetic overflow, too-small disks and overlapping layouts.
- Write and verify GPT metadata with rollback/recovery strategy; never format
  or overwrite the selected disk as a side effect of merely selecting it.
- Exercise failure injection on host-side memory-backed block devices.
