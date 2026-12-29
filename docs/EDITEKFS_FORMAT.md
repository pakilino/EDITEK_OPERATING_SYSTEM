# EDITEKFS version 3 storage format

## On-disk layout

EDITEKFS v3 is stored inside the supplied block-device volume. It does not write the device's LBA 0 partition table.

| LBA range | Purpose |
|---|---|
| 1 | One-sector superblock |
| 2–65 | 64 one-sector node records |
| 66 onward | File payload data sectors |

The superblock records the magic `EDITEKFS`, format version 3, node count, volume sector count, data start LBA, and data-sector count. Mount rejects a mismatched version or inconsistent data-area bounds.

Each 512-byte node record contains:
- Record magic `EDN3`
- Node type and parent index
- A fixed-length name
- Exact 64-bit file size
- First data LBA and allocated sector count
- A 64-bit FNV-1a file-payload checksum
- A 160-byte inline payload/preview field
- An FNV-1a metadata checksum and reserved bytes

Directories must have zero file size and no data extent.

## File payloads

Files of up to 160 bytes are stored inline in the node record. The explicit file size is authoritative, so the bytes may include zero values and need not be NUL-terminated.

Larger files store their first 160 bytes as a display preview in the node record and store the complete byte stream in a contiguous extent beginning at or after LBA 66. The final sector is zero-padded. Reads accept an offset and length and return the exact number of bytes read. Each file has a 64-bit FNV-1a checksum over exactly its declared file size, excluding sector padding. Inline payload checksums are checked when the node is read; external payload checksums are verified before any read range is returned. A partial read therefore verifies the complete file first.

The allocator uses first-fit contiguous extents and scans the node table to avoid overlap. It does not yet use a bitmap or support fragmented multi-extent files. A write can fail if no sufficiently large contiguous run exists even when the total free-sector count is larger than the requested file.

## Update ordering and failure behavior

For a replacement larger than 160 bytes:
1. Keep the old node metadata and old extent reserved.
2. Find a new non-overlapping contiguous extent.
3. Write the new payload sectors.
4. Flush the device.
5. Publish the new file size and extent in the node record, then flush metadata.

If a data-sector write fails, the old metadata and old extent remain authoritative. Newly written sectors are unreferenced and can be reused. Replacing a file with an inline payload updates its node record and releases any previous external extent logically.

Deleting a file clears its node record; its former data extent becomes available to the allocator. Large-file copies allocate a second extent and copy sectors through a one-sector buffer, so the kernel does not need to hold the whole file in memory. The copy loop verifies the source payload checksum before publishing the destination metadata.

## Validation and limitations

Mount checks node metadata checksums, file-size/extent consistency, data-area bounds, and overlap between extents. Payload checksums are verified when a file is read or copied rather than scanning all data sectors at mount time. Host tests corrupt payload bytes and verify read rejection, corrupt extent metadata and verify mount rejection, construct a checksummed overlapping extent, and verify that a corrupted source cannot be copied.

EDITEKFS v1 and v2 volumes are rejected. There is no automatic migration to v3. Reformatting is destructive and must only be performed by an explicitly requested installer action on the selected volume.

The VFS exposes binary-safe create/read/write/copy functions over EDITEKFS. The graphical file manager recognizes ELF files and can launch the supported static ELF64 subset through the process and scheduler path; broader executable compatibility and user-mode file I/O remain future work.

## CI policy

GitHub Actions runs host-side filesystem tests, builds the freestanding kernel, creates the ISO artifact, and uploads it. It must not boot or test generated ISO files; the owner will perform ISO testing manually later.
