# EDITEK installer GPT writer v1

This module writes GPT metadata for the exact layout produced by
`editek_install_layout_plan`. It creates two partition entries: a standard
EFI System Partition and an EDITEK-reserved system-volume partition.

## Commit sequence

1. Write backup partition-entry array and backup GPT header; flush.
2. Write primary partition-entry array and primary GPT header; flush.
3. Write the protective MBR; flush.
4. Read back the MBR, both headers and both entry arrays; compare with the
   intended bytes before reporting success.

The caller supplies nonzero, distinct disk and partition GUIDs. This module
does not generate random GUIDs, format filesystems, copy payload files, change
firmware boot entries, or launch the installed OS.

## Safety boundary

The writer is not connected to the installer UI and must not be called on a
real disk yet. It is tested only with a sparse memory-backed block device.
Failures are returned to the caller; a failure can leave partially written
GPT metadata, so the caller must stop and enter a recovery/error path. A
transactional rollback/recovery design and explicit disk-identity confirmation
are still required before real-device integration.
