# EDITEK OS FAT32 support

The FAT32 module is primarily a package-source reader used to discover EDITEKP1 application packages on separate FAT32 partitions. It has constrained existing-file rewrite and cluster-allocation primitives, but it is not yet integrated as a general writable filesystem for the Files app; native writable storage remains EDITEKFS.

## Implemented

- Validates the FAT32 boot-sector signature, sector size, cluster geometry, FAT count, active FAT selection, reserved area, FAT capacity, and volume bounds.
- Enumerates root and caller-selected subdirectory clusters.
- Supports 8.3 aliases and validated printable-ASCII long filenames up to 255 bytes.
- Validates LFN sequence order, reserved metadata, and the short-name checksum; malformed or unsupported UTF-16 names safely fall back to the 8.3 alias.
- Reads file ranges across multiple clusters.
- Rewrites existing regular files in-place when their current cluster chain has sufficient capacity; updates file size after flushing data.
- Allocates and zeroes one free cluster, respects FAT mirroring/active-FAT selection, preserves reserved entry bits, and attempts rollback if a mirrored FAT write fails.
- Bounds-checks cluster-to-sector calculations and file offsets.
- Detects invalid, reserved, bad, prematurely terminated, and cyclic cluster chains.
- Uses the existing bounded block-device interface.

## Package discovery limits

The Files application scans detected storage-device partitions for read-only FAT32 package-source volumes. Press F7 to search each volume breadth-first for .EDP packages. The current scan is bounded to 64 distinct directories per volume and 64 entries per directory. The package suffix is matched case-insensitively. After at least one package installs, Files opens /APPLICATIONS; press A later to return to that folder.

## Not implemented yet

- Integrating the cluster allocator into FAT32 file creation, directory creation, chain extension, deletion, and cluster reclamation.
- FAT32 formatting.
- Full Unicode LFN decoding; unsupported UTF-16 names use their 8.3 aliases.
- USB mass-storage support, hot-plug, and removable-device notifications.
- Unbounded directory enumeration or an indexed package catalogue.

Host-side tests cover volume geometry, active FAT selection, mirrored and active-FAT allocation, full-volume exhaustion, failed mirrored-write rollback, LFN validation/fallback, directory traversal, file reads, in-place file writes, write protection, and cluster-chain corruption. CI builds and uploads the BIOS/UEFI ISO artifact but does not boot or test generated ISO files; the owner performs ISO testing later.


## Cluster allocation milestone

The FAT32 layer includes a bounded single-cluster allocator. It scans valid cluster entries from a next-free hint, follows active-FAT selection when mirroring is disabled, updates every FAT copy when mirroring is enabled, preserves the reserved high nibble of each FAT entry, zeroes the cluster before marking it allocated, and flushes data and FAT metadata. The allocator returns an unlinked cluster; callers must link it into a directory or file chain. File/directory creation, chain extension, and cluster reclamation remain future work.


## Short-name rename

Writable FAT32 volumes support renaming a regular file or directory whose directory entry has no preceding long-filename slots. The replacement must be a valid 8.3 ASCII name (A-Z, 0-9, underscore, or hyphen); existing names and read-only/protected entries are rejected. Entries that use LFNs are deliberately refused so the operation never leaves stale long-filename records behind. The File Manager exposes this operation with the M key while previewing an item.

## Empty directory deletion

The writable FAT32 API supports deleting an empty non-root directory. The operation refuses read-only, root, stale, malformed, protected, and non-empty directory entries. The File Manager asks for explicit confirmation before deletion. Recursive FAT32 directory deletion is intentionally not supported yet; move any contents first. The operation releases the directory cluster chain after marking the parent entry deleted and flushing the directory metadata.
