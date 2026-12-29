# EDITEK OS FAT32 read-only support

The current FAT32 module is a read-only block-device filesystem reader intended as a foundation for importing application packages from a separate FAT32 partition.

## Implemented

- Validates the FAT32 boot-sector signature, sector size, cluster geometry, FAT count, reserved area, FAT capacity, and volume bounds.
- Enumerates entries in the root directory using 8.3 short names.
- Reads file ranges across multiple clusters.
- Bounds-checks cluster-to-sector calculations and file offsets.
- Detects invalid, reserved, bad, prematurely terminated, and cyclic cluster chains.
- Uses the existing bounded block-device interface.

## Not implemented yet

- Long file names (LFN).
- Nested directory traversal.
- FAT32 writes or formatting.
- Automatic discovery and mounting of FAT32 partitions in the desktop.
- Automatic partition discovery/mounting and a graphical package import workflow.
- USB mass-storage support.

The driver and package-import API are exercised by host-side tests only. The package API can install a supplied FAT32 root-directory file after a caller mounts a FAT32 volume. Automatic partition discovery/mounting and the Files/Installer import UI are still future work. CI does not boot or test an ISO.
