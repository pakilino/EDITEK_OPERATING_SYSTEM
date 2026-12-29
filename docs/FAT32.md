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
- Long filenames (LFN), nested directory traversal, FAT32 writes or formatting.
- Hot-plug/USB mass-storage support and browsing nested FAT32 directories.
- USB mass-storage support.

The kernel scans detected ATA partitions for read-only FAT32 volumes. In Files, press F7 to import .EDP files from the root directory of mounted FAT32 volumes. After at least one package installs, Files opens /APPLICATIONS; press A later to return to that folder. Only 8.3 root entries are supported; LFN, nested directories, hot-plug, and USB mass storage remain future work. Host-side tests cover the reader and package-import API. CI does not boot or test an ISO.
