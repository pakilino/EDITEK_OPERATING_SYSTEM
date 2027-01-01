# EDITEK installer Phase 2: filesystem preparation v1

## FAT32 EFI System Partition

`editek_fat32_format` formats a partition-relative 512-byte-sector block
device with FAT32 using 4 KiB clusters, two FAT copies, a 32-sector reserved
area, root cluster 2, primary/backup boot sectors and FSInfo records. It
initializes both FATs and the root directory, writes the boot sector last as
the filesystem activation point, flushes, and reads critical metadata back.

The formatter refuses devices without read/write/flush callbacks, a zero
volume ID, disks too small for a standards-sized FAT32 cluster count, and
sector counts that exceed FAT32's 32-bit total-sector field.

The formatter is destructive. It must only be called after an explicit
confirmation naming the exact destination partition. It is not connected to
the installer UI or physical disks. An interrupted format invalidates the old
boot sector and leaves the partition unmountable until formatted again; it
does not restore prior contents.

## EDITEK system partition

The repository's existing `editekfs_install` routine formats an EDITEKFS
volume and writes its starter directory tree. EDITEKFS v2 is currently a
small node-based filesystem; it is not yet a full general-purpose root
filesystem image. The Phase 1 install payload is boot files only and does not
contain a complete OS root filesystem.

## Validation

The host-side test uses a sparse memory-backed block device, exercises
format/mount/readback, rejects undersized devices and missing flush support,
and injects early write/flush failures. No ISO is booted and no physical disk
is modified.

## Remaining integration gates

- Define a complete installed-root filesystem and the kernel's root-volume
  mount/boot contract.
- Add a recovery screen/state for an interrupted install.
- Bind disk identity and partition geometry to the confirmation token.
- Integrate GPT + filesystem creation + payload copy as one staged installer
  transaction only after those pieces exist.
- Add rollback/cleanup for files created on the ESP; never silently replace
  existing boot files.
