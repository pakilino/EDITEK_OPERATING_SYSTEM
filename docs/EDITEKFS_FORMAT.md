# EDITEKFS version 2 storage format

## On-disk layout

EDITEKFS v2 is stored inside the supplied block-device volume. It does not write the device's LBA 0 partition table.

| LBA range | Purpose |
|---|---|
| 1 | One-sector superblock |
| 2–65 | 64 one-sector node records |
| 66 onward | File payload data sectors |

The superblock records the magic `EDITEKFS`, format version 2, node count, volume sector count, data start LBA, and data-sector count. Mount rejects a mismatched version or inconsistent data-area bounds.

Each 512-byte node record contains:
- Record magic `EDN2`
- Node type and parent index
- A fixed-length name
- Exact 64-bit file size
- First data LBA and allocated sector count
- A 160-byte inline payload/preview field
- An FNV-1a metadata checksum and reserved bytes

Directories must have zero file size and no data extent.

## File payloads

Files of up to 160 bytes are stored inline in the node record. The explicit file size is authoritative, so the bytes may include zero values and need not be NUL-terminated.

Larger files store their first 160 bytes as a display preview in the node record and store the complete byte stream in a contiguous extent beginning at or after LBA 66. The final sector is zero-padded. Reads accept an offset and length and return the exact number of bytes read. New and rewritten files carry a per-file FNV-1a payload checksum in the node's formerly reserved fields; the marker and checksum are covered by the node metadata checksum. A checksummed read verifies the complete file even when the caller requests only a range. This detects corruption outside the requested range at the cost of reading the complete file for each read call.

The allocator uses first-fit contiguous extents and scans the node table to avoid overlap. It does not yet use a bitmap or support fragmented multi-extent files. A write can fail if no sufficiently large contiguous run exists even when the total free-sector count is larger than the requested file.

## Update ordering and failure behavior

For a replacement larger than 160 bytes:
1. Keep the old node metadata and old extent reserved.
2. Find a new non-overlapping contiguous extent.
3. Write the new payload sectors.
4. Flush the device.
5. Publish the new file size and extent in the node record, then flush metadata.

If a data-sector write fails, the old metadata and old extent remain authoritative. Newly written sectors are unreferenced and can be reused. Replacing a file with an inline payload updates its node record and releases any previous external extent logically.

Deleting a file clears its node record; its former data extent becomes available to the allocator. Large-file copies allocate a second extent and copy sectors through a one-sector buffer, so the kernel does not need to hold the whole file in memory.

## Validation and limitations

Mount checks node checksums, file-size/extent consistency, data-area bounds, and overlap between extents. Host tests also corrupt an extent field and verify that mount rejects the volume, and construct a checksummed overlapping extent to verify overlap rejection. Metadata and newly written file payloads have FNV-1a checksums. Existing v2 records with a zero checksum marker remain readable for compatibility but do not gain retroactive payload verification until rewritten. The checksum detects accidental corruption; it is not cryptographic authentication.

EDITEKFS v1 volumes are rejected by the normal mount path. An explicit copy migration API can validate a v1 source and copy its directory tree and inline text files into a separate v2 destination. It rejects a shared source/destination backing context, unreadable destinations, insufficient destination capacity, corrupt checksums, invalid parent trees, cycles, and duplicate sibling names. The destination is formatted only after the entire source has been validated; the v1 source is never modified. The installer exposes this as an explicit migration wizard: select a v1 source partition, select a different destination partition, review the warning that the destination will be formatted, and confirm. The source partition is never selected as the destination. This migration preserves the v1 text-file content model; it does not invent binary data that v1 could not store. Rewriting an old v2 file through the VFS adds the payload checksum. Reformatting remains destructive and must only be performed by an explicitly requested installer action on the selected volume.

The VFS exposes binary-safe create/read/write functions over EDITEKFS. The graphical file manager can identify larger binary files, but user-mode ELF launch is not yet integrated.

## CI policy

GitHub Actions runs host-side filesystem tests, builds the freestanding kernel, creates the ISO artifact, and uploads it. It must not boot or test generated ISO files; the owner will perform ISO testing manually later.
