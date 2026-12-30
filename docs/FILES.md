# EDITEK OS Files application

The Files application operates on the writable EDITEKFS volume. FAT32 volumes are currently package-source volumes for importing EDITEKP1 applications, not general-purpose writable mounts.

## Keyboard controls

- Up / Down: change the selected item.
- Enter: open a folder, open a text preview, or launch/install a supported EDITEK application/package.
- Backspace: go to the parent folder or close a preview.
- C: create a folder.
- N: create a new text file.
- M: rename the selected item.
- D: delete the selected item. Directories must be empty.
- E: edit a supported small text file.
- Ctrl+C: copy the selected file or folder.
- Ctrl+X: cut the selected file or folder for moving.
- Ctrl+V: paste. For copies, enter a new name. Folder copies include nested folders and files.
- U: start the guarded uninstall flow for a supported installed application.
- F7: scan FAT32 package-source volumes and import supported packages.
- A: open the installed Applications folder.

## Current limits

- The built-in text editor is limited to the small-file preview/edit buffer; the native Notepad app uses the file-data API for larger files.
- Folder deletion is allowed only when the folder is empty.
- Recursive folder copy is bounded by the fixed VFS node limit and available disk space. If the operation cannot complete, the VFS attempts to remove the partial copy.
- FAT32 write support is limited to existing-file rewrites within already allocated capacity and a single-cluster allocation primitive; it is not exposed as general writable FAT32 storage.
- Package manifests are protected from direct rename/edit/delete operations. The core SYSTEM and APPLICATIONS directories are protected from direct rename, move, and delete operations.
- If no writable EDITEKFS volume is attached, the fallback RAM filesystem is temporary and does not persist across reboot.
