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

The allocator uses best-fit contiguous extents: it sorts the bounded node-table extents, chooses the smallest free run that can hold the file, and preserves larger runs for later large files. It still does not support fragmented multi-extent files, so a write can fail if no single contiguous run is large enough even when total free-sector count is larger than the request. Best-fit reduces avoidable fragmentation but does not eliminate external fragmentation.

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

EDITEKFS v1 volumes are not mounted as v2. An explicit copy migration is available through `editekfs_migrate_v1(source, destination)`: it validates the v1 superblock, every node checksum, names, parent relationships, directory ancestry, and sibling-name uniqueness, then writes a v2 copy to a separate destination volume. The source remains untouched, so an interrupted migration cannot destroy the original volume. The destination must be a different block-device or partition volume with readable and writable access and enough capacity for a v2 volume. Exact aliases with the same backing context, geometry, callbacks, and name are rejected; callers must still ensure that differently named wrappers do not refer to the same volume. The migration preserves v1 inline text files; v1 had no external binary extents. Invalid or inconsistent source metadata is rejected before the destination is formatted. Rewriting an old v2 file through the VFS adds the payload checksum. Reformatting is destructive and must only be performed by an explicitly requested installer action on the selected volume.

The VFS exposes binary-safe create/read/write functions over EDITEKFS. The graphical file manager can identify larger binary files, but user-mode ELF launch is not yet integrated.

## CI policy

GitHub Actions runs host-side filesystem tests, builds the freestanding kernel, creates the ISO artifact, and uploads it. It must not boot or test generated ISO files; the owner will perform ISO testing manually later.
