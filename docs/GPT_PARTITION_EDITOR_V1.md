# EDITEK GPT Partition Editor (v1)

The installer GPT editor exposes metadata-only create and delete operations in
`src/install_gpt.h`:

- `editek_gpt_create_partition()` creates one GPT entry in the first free slot.
- `editek_gpt_delete_partition()` clears only the requested 1-based GPT entry slot.

Both operations preserve other entries and do not format partition contents.
They require a valid protective MBR and matching, CRC-valid primary and backup
GPT headers and entry arrays using the project's 128-entry, 128-byte GPT layout.
They reject invalid bounds, overlapping entries, duplicate partition GUIDs,
unsupported table geometry, and malformed names before writing.

Changes are written to the backup GPT first and then the primary GPT. Both
copies are read back and checked. If a write, flush, or verification fails, the
editor attempts to restore the previous metadata and verifies the rollback.
Return values are 1 for success, 0 for a rejected or successfully rolled-back
operation, and -1 when rollback cannot be verified. A -1 result requires the
installer to stop all further disk writes and report that the disk's partition
metadata may need recovery.

These APIs are not yet wired to the installer's interactive New/Delete buttons.
They do not format filesystems, install EDITEK into an existing partition, or
make a disk bootable. Those remain separate implementation steps. The existing
`editek_install_gpt_write()` remains a whole-disk layout writer for the
explicit empty-disk installation path; it must not be used for preserving
existing partitions.
