# EDITEK Native Executable Format (EDITEKX1)

The `.EDX` file is the native x86-64 executable image consumed by the EDITEK
process loader. SDK builds may use ELF as a linker intermediate, but the
`edxpack` tool converts the loadable segments into this format before an
application package is created.

## Header

All integer fields are little-endian. The header is exactly 64 bytes.

| Offset | Size | Field | Required value / meaning |
|---:|---:|---|---|
| 0 | 8 | Magic | ASCII `EDITEKX1` |
| 8 | 4 | Version | 1 |
| 12 | 4 | Architecture | `0x8664` (x86-64) |
| 16 | 4 | Header size | 64 |
| 20 | 4 | Segment count | 1–16 |
| 24 | 8 | Entry | User virtual address in an executable segment |
| 32 | 8 | Image size | Exact file length in bytes |
| 40 | 8 | Segment-table offset | 64 |
| 48 | 8 | Payload offset | 16-byte aligned; after the segment table |
| 56 | 8 | Checksum | FNV-1a 64-bit over bytes starting at offset 64 |

The checksum uses offset basis `14695981039346656037` and prime
`1099511628211`. The header itself is excluded from the checksum.

## Segment descriptor

Each descriptor is exactly 40 bytes and appears in the segment table.

| Offset | Size | Field | Meaning |
|---:|---:|---|---|
| 0 | 8 | Virtual address | Page-aligned user virtual address |
| 8 | 8 | File offset | Absolute offset in the .EDX image |
| 16 | 8 | File size | Number of bytes copied from the file |
| 24 | 8 | Memory size | Bytes mapped for the segment; must be nonzero |
| 32 | 4 | Flags | Bit 0 execute, bit 1 write, bit 2 read |
| 36 | 4 | Alignment | 4096 |

The file size cannot exceed the memory size. File ranges must be inside the
image and begin at or after the payload offset. Virtual ranges must be inside
the user address space and cannot overlap. Writable-executable segments are
rejected. The entry address must be inside an executable segment.

The loader maps each segment into the process address space, copies the file
bytes, leaves the remaining memory zero-initialized, and creates a separate
non-executable user stack. Invalid headers, checksums, ranges, permissions,
overlaps, or entry points are rejected before the image is run.

## Build pipeline

1. The SDK compiler and linker produce a static ELF intermediate.
2. `build/edxpack INPUT.ELF OUTPUT.EDX` converts supported loadable segments
   into EDITEKX1.
3. `build/edipack` validates the native executable and places it in an
   installable `.EDP` application package.

The kernel retains a legacy ELF loader fallback for packages created before
EDITEKX1 was introduced. New SDK packages and the QEMU package-launch smoke
test use EDITEKX1.
