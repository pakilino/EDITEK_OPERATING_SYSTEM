# EDITEK OS File Manager

The Files window supports directory navigation and basic file operations through
the EDITEK VFS. Use the arrow keys to select an item, Enter to open a folder or
preview a file, and Backspace to return to the parent folder or close a preview.

## Keyboard shortcuts

| Key | Operation |
|---|---|
| C | Create a folder in the current directory |
| N | Create a new text file |
| M | Rename the selected file or folder |
| D | Delete the selected file or empty folder |
| E | Edit the selected text file |
| F8 | Copy the selected file to the clipboard |
| F9 | Cut the selected file or folder for moving |
| F10 | Paste into the current directory |

After F8 or F9, navigate to the destination directory and press F10. Copy
supports files, including binary files. Cut/paste moves files and folders.
Destination-name collisions are rejected. Directory moves that would create a
cycle are rejected by the VFS. Deleting a non-empty directory is refused.

The file manager uses the same VFS operations as user applications, so file
copies and moves update persistent EDITEKFS metadata when disk storage is
mounted. Multi-selection, drag-and-drop, directory copying, and file properties
are not implemented yet.
