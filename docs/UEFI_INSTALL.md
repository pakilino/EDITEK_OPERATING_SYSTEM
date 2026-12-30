# EDITEK OS UEFI installation (prototype)

The installer copies EDITEK OS files to an **existing writable FAT32 EFI System Partition (ESP)**. It does not format or repartition the disk and refuses to replace existing files at its EDITEK target paths.

## Files created

- `EFI/EDITEK/BOOTX64.EFI` — Limine x86-64 UEFI loader
- `BOOT/EDITEK-K.ELF` — EDITEK OS kernel
- `limine.conf` — Limine startup configuration at the ESP root

The installer estimates the required data and directory clusters from the active FAT before writing, and refuses an ESP that lacks the conservative reserve. It reads each file back and compares it with the source payload. It validates the kernel as x86-64 ELF, the UEFI loader as x86-64 PE32+, and the configuration's installed kernel path.

## Starting the installed system

The installer does not create a UEFI NVRAM boot entry. After a successful copy, use the firmware's **Boot from File** option or add a custom boot entry pointing to:

`\EFI\EDITEK\BOOTX64.EFI`

The installer does not install BIOS hard-disk boot stages. Secure Boot is not supported by this prototype.

## Validation warning

CI tests use mock block devices and verify filesystem writes and readback. They do not prove that the ISO or installed system boots on physical hardware. Validate only with a disposable virtual disk or test machine and keep important data on separate, backed-up storage. Do not use this prototype as the only operating system on a primary computer.
