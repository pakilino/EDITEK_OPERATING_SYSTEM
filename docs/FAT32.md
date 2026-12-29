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
- Importing .EDP packages from FAT32 into EDITEKFS.
- USB mass-storage support.

The driver is currently exercised by host-side tests only. It does not boot or test an ISO. The next integration step is to identify FAT32 partitions in the kernel and expose read-only package import through the Files/Installer interface.
