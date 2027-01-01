# EDITEK empty-disk installation v1

## Intended boot sequence

The installer ISO and the installed system deliberately use different Limine configurations:

- `limine.conf` is the removable-media configuration. Its default entry is **EDITEK OS Installer**; the live desktop is a separately selectable recovery entry.
- `limine-installed.conf` is copied to the installed EFI System Partition as `/limine.conf`. It starts the normal EDITEK desktop and does not contain the storage-setup command line.

When the removable-media installer entry is selected, the kernel opens the installer-only full-screen interface. It does not render the desktop or taskbar behind the installer.

## Empty-disk layout

After the user selects a physical disk and confirms the destructive operation, the installer:

1. Plans a GPT layout for that disk.
2. Writes and verifies the primary and backup GPT metadata.
3. Creates a 512 MiB EFI System Partition and an EDITEK system partition using the remaining usable space.
4. Formats the ESP as FAT32 and the system partition as EDITEKFS v2.
5. Mounts the persistent EDITEKFS system volume and installs the native Hello, Window Demo, and Notepad packages.
6. Installs the kernel, Limine UEFI executable, and installed-system boot configuration to the ESP.
7. Flushes the devices and checks the installed application manifests before reporting success.

The kernel's installed-root discovery identifies the system volume by its project-reserved GPT type GUID and mounts it before falling back to legacy data volumes.

## Destructive-operation safeguards

- Disk selection alone performs no writes.
- The final screen identifies the selected disk and explicitly warns that all existing partitions and files on it will be destroyed.
- The GPT writer snapshots the previous GPT metadata before writing. On a reported failure it restores the prior metadata and verifies the restoration. It returns a distinct failure result if restoration cannot be verified; the installer must stop before formatting.
- Formatting and payload writes begin only after the user confirms the selected physical disk.
- A failed installation must not be reported as successful. If a failure occurs after partitioning or formatting, the selected disk may be left partially installed and must not be treated as bootable.

## Current support boundary

- This v1 disk installer targets writable 512-byte-sector SATA/AHCI disks and installs a GPT/UEFI system.
- Secure Boot is unsupported.
- BIOS/legacy boot installation, NVMe, and USB storage drivers are not provided by this installer path.
- The standard UEFI fallback loader is installed at `EFI/BOOT/BOOTX64.EFI`; firmware may require the user to select the installed disk from its boot menu.
- CI builds and host-side tests do not prove real firmware or drive compatibility. The owner performs all ISO boot and hardware acceptance testing; no automated ISO boot test is performed.
