# EDITEK GPT Partition Editor

The installer now has a confirmed keyboard-driven GPT partition workflow.

- Press **N** to create a Microsoft Basic Data partition in the first aligned free extent.
- Press **D** to delete the selected GPT partition after a second confirmation.
- The selected disk's partition list is refreshed after successful metadata changes.
- The currently mounted system disk is protected from partition-table edits.
- Both GPT copies are validated and updated, with readback verification and rollback attempts.

The **Format** command and installation into a selected existing partition are not yet implemented. The separate whole-disk installation path remains destructive and must not be confused with the preserve-existing-partitions workflow.

The partition editor currently supports the project's standard GPT layout of 128 entries, each 128 bytes. It refuses unsupported or malformed GPT layouts rather than rewriting them.
