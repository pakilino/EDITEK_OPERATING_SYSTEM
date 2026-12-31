# EDITEK OS UEFI installation (MVP prototype)

The installer copies EDITEK OS boot files to an **existing writable FAT32 EFI System Partition (ESP)**. It does not format or repartition a disk. It refuses to overwrite files already present at its EDITEK-specific target paths.

> **Hardware-validation warning:** this installer is still a prototype. CI exercises filesystem logic with mock block devices; it does not prove that firmware will boot the installed system. Use a disposable GPT test disk and keep important data on a separate, backed-up device. Do not install over a primary operating-system disk.

## Before installation

- Confirm the selected partition is the intended EFI System Partition (ESP), formatted as FAT32, and writable.
- Confirm the source and destination are different partitions.
- Review the exact disk model, partition size, and selected ESP before confirming.
- Ensure the ESP has enough free clusters for all payloads and directory entries. The installer performs a conservative free-space preflight and refuses to proceed when capacity is insufficient.
- The current installer does not format, repartition, or create firmware NVRAM boot variables.

## Files installed

- `EFI/EDITEK/BOOTX64.EFI` — EDITEK's Limine x86-64 UEFI loader.
- `BOOT/EDITEK-K.ELF` — EDITEK OS kernel.
- `limine.conf` — Limine startup configuration at the ESP root.
- `EFI/BOOT/BOOTX64.EFI` — standard removable-media fallback loader, **only if this path is unused**.

The standard fallback loader is never overwritten. If another operating system or vendor already owns `EFI/BOOT/BOOTX64.EFI`, the installer preserves it and retains the EDITEK-specific loader at `EFI/EDITEK/BOOTX64.EFI`.

## Verification and failure behavior

Before writing, the installer validates the kernel as x86-64 ELF, the UEFI loader as x86-64 PE32+, and required startup configuration entries. It checks for conflicting target files and estimates the required clusters.

Each newly created payload file is read back and compared with its source bytes. A failed write or verification triggers best-effort removal of files created by that installation attempt. A failed operation must be treated as an unsuccessful installation; do not assume the ESP is ready to boot. Inspect the installer result and the target ESP before retrying.

The installer flushes the device and performs a fresh FAT32 mount for read-back verification. This is filesystem-level verification, not a firmware boot test.

## Starting the installed system

The installer **does not create a UEFI NVRAM boot entry**. After a successful installation:

1. Open the firmware's one-time boot menu or **Boot from File** option.
2. Try the standard fallback path `\\EFI\\BOOT\\BOOTX64.EFI` if it was installed.
3. Otherwise, add or select an entry pointing to `\\EFI\\EDITEK\\BOOTX64.EFI`.
4. Select the EDITEK entry and verify that the installed kernel starts.

Firmware behavior varies. The presence of either EFI file does not prove that the firmware has registered or selected it.

## Current limitations

- UEFI installation only; BIOS hard-disk installation stages are not provided.
- Secure Boot is not supported by this prototype.
- Firmware NVRAM boot-entry creation is not implemented.
- Only existing writable FAT32 ESPs are supported; the installer does not create or resize partitions.
- Physical installation and installed-disk boot remain owner-run hardware validation gates.

## Required owner validation

On a disposable GPT test disk, record the PC/motherboard, firmware vendor/version, UEFI mode, storage controller mode, disk model, and ESP size. Verify that the installer selects the intended ESP, refuses conflicting EDITEK target files, preserves an existing fallback loader, handles insufficient free space without claiming success, and verifies every installed file. Then use firmware Boot from File or manually add the EDITEK entry and test the installed boot path.

Do not advertise the installer as hardware-validated until these checks pass on the exact documented hardware profile.
