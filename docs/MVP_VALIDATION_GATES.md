# EDITEK OS MVP Validation Gates

This checklist separates implementation evidence, automated CI evidence, and owner-run hardware evidence. A successful compile or ISO packaging job is not a hardware validation result.

## Known-good baseline

- Baseline commit: `e598fac5b4979ff5959c9b39d884ac3c4adb0573` (the source used by build #2618).
- Build #2618 completed its automated kernel, BIOS/UEFI ISO packaging, checksum, and artifact steps.
- The project owner confirmed that #2618 fixed the previous black-screen issue. Preserve this source line as the recovery baseline.
- PR #117 is divergent from this baseline and must not be merged without a deliberate, reviewed port of individual changes.

## MVP engineering status

| Area | Implemented / automated evidence | Remaining gate |
|---|---|---|
| Boot media | #2618 is the known-good build; CI packages BIOS and UEFI media. | Owner records exact firmware mode and hardware; verify both modes separately before advertising both. |
| Storage | Legacy ATA PIO fallback plus initial AHCI SATA DMA path; PCI/ABAR discovery, bounded HBA handoff/enable, active SATA port scan, DMA allocation, all-port quiesce, verified PCI bus-master disable before DMA allocation, CLB/FB programming with bus mastering off, verified enable after setup, PxCI command submission, FIS reception, IDENTIFY, LBA48 DMA read/write/flush, TFES plus independent TFD.ERR/TFD.DF fail-closed handling for IDENTIFY and DMA/flush commands, DMA timeout resource retention, and common block-device integration. ATA PIO validates IDENTIFY cache metadata, rejects absent/error/non-idle status for flush completion, and waits for selected devices before task-file commands. GPT checks reserve the backup entry array; host tests cover partition bounds. Host tests and CI pass, including injected FAT32 data-flush failure proving a new file's metadata is not published and its allocated cluster is reclaimed, plus direct AHCI FLUSH CACHE EXT coverage for PxTFD.DF without PxIS.TFES. | Owner must validate the exact AHCI controller/drive/firmware, disk persistence, cache flush, reboot, and shutdown on a disposable disk. AHCI limits: first AHCI 1.0 controller only, 512-byte logical sectors, LBA48, serialized slot zero, no NCQ/interrupts/ATAPI/NVMe/multi-controller/hot-plug/advanced recovery. ATA PIO remains fallback. |
| File Manager | EDITEKFS create/read/write/rename/move/copy/delete; mount-time validation of the rooted directory tree, file extents, checksums, and zero-filled free node sectors; FAT32 browse/import; ASCII LFN file/folder creation up to 255 characters; LFN rename with directory-record relocation when additional slots are required; LFN slot reclamation on deletion; regular-file and folder copy/move between FAT32 volumes and EDITEKFS (16 MiB limit when EDITEKFS participates). | editor support beyond 32,768 printable-ASCII bytes, FAT32-to-EDITEKFS imports of nested names longer than 24 characters, and owner validation of graphical workflows/persistence. Recursive folder transfers in both directions are limited to eight levels and 16 MiB per file. |
| UEFI installer | Selects writable FAT32 EFI System Partitions, explicit confirmation, non-formatting copy, payload validation, read-back verification. | Does not create firmware NVRAM entries. Owner must verify installation and boot from a disposable GPT disk. |
| Desktop/input | Desktop shell, app windows, taskbar, keyboard routing, mouse detection, Settings and Diagnostics; Diagnostics reports ACPI S5 metadata availability without promising hardware power-off. | Owner must verify keyboard/mouse, focus, move/resize/minimize/restore/close, task switching, and responsiveness on target hardware. |
| Power | Flushes writable disks before shutdown/restart; confirmed shutdown attempts a bounded ACPI S5 request using static AML _S5_ metadata and validated legacy PM1a/PM1b ports; SCI enable is bounded; host tests cover extended PM1a and PM1b GAS precedence so unsupported extended blocks never fall back to legacy ports; unsupported cases fall back to safe halt. Restart retains the legacy reset request. | Owner must validate S5 and reset behavior on the target PC/firmware. Extended GAS PM1 blocks are unsupported; do not claim universal or hardware-validated automatic power-off. |
| Native apps | Native executable/package path and included Hello, Window Demo, and Notepad packages. | Owner must verify install/launch/uninstall behavior and ensure failed installs are not left marked installed. |
| Release | CI creates ISO artifacts and checksums. | Record supported hardware, known limitations, recovery steps, release notes, and owner test evidence. |

## Owner hardware validation record

Use a spare, disposable disk. Never run destructive installer or write tests against a primary OS disk or important data.

### Hardware profile

- Test date:
- EDITEK commit / ISO build:
- PC or motherboard model:
- CPU:
- Firmware vendor/version:
- Firmware mode (UEFI or BIOS):
- Secure Boot state:
- Storage controller mode:
- Disk model and capacity:
- Logical sector size:
- RAM:
- Display / resolution:
- Keyboard and mouse:

### Test results

For each item record PASS, FAIL, or NOT TESTED, plus notes and logs.

| Test | Result | Notes |
|---|---|---|
| Boot removable ISO in UEFI mode | NOT TESTED | Record exact firmware configuration. |
| Boot removable ISO in BIOS mode | NOT TESTED | Test separately; do not infer from UEFI. |
| Live desktop and Diagnostics start | NOT TESTED | No black screen, hang, or unexplained error. |
| Keyboard input and shortcuts | NOT TESTED | Include confirmation overlays and Escape cancellation. |
| Mouse movement and click | NOT TESTED | Include window focus and taskbar interaction. |
| Window focus, move, resize, minimize, restore, close | NOT TESTED | Test each operation. |
| Included native apps | NOT TESTED | Open, use, close; verify app switching. |
| Physical disk and partition inventory | NOT TESTED | Verify model, capacity, controller/path, and partition boundaries. |
| Browse existing disks without modifying them | NOT TESTED | Confirm discovery is non-destructive. |
| FAT32 browse and file import | NOT TESTED | Include nested directories and long names. |
| FAT32 create/edit/rename/delete, including long ASCII names | NOT TESTED | Use only a disposable test partition; verify long-name slot reuse and record supported-name limits. |
| FAT32 ↔ EDITEKFS file/folder copy/move and FAT32 ↔ FAT32 file/folder copy/move | NOT TESTED | Test small and empty files, nested folders up to the eight-level limit, read-only contents, and persistence. FAT32-to-EDITEKFS child names are limited to 24 characters. |
| 32 KiB printable-ASCII text editing on EDITEKFS and FAT32 | NOT TESTED | Verify open, edit, save, reopen, and persistence for files larger than 1 KiB on a disposable disk. |
| EDITEKFS create/copy/move/rename/delete | NOT TESTED | Verify nested directories and persistence. |
| Reboot and confirm written data persists | NOT TESTED | Confirm content, not only filenames. |
| Unsupported/read-only disk is reported honestly | NOT TESTED | Verify writes are not offered or falsely reported as successful. |
| UEFI installer identifies the correct ESP | NOT TESTED | Use a disposable GPT disk only. |
| Installer confirmation and non-formatting copy | NOT TESTED | Confirm existing files are not replaced. |
| Installed UEFI files pass verification | NOT TESTED | Record installer result. |
| Firmware launches installed EDITEK entry | NOT TESTED | Add/select `EFI/EDITEK/BOOTX64.EFI` manually. |
| Restart after disk writes | NOT TESTED | Confirm writes flush before reset. |
| Shutdown after disk writes | NOT TESTED | Confirm safe halt and physical power-off instruction. |
| ACPI S5 shutdown on target firmware | NOT TESTED | Verify actual power-off after successful disk flush; confirm unsupported/failed ACPI falls back to safe halt and manual power-off. |
| Recovery procedure | NOT TESTED | Record recovery media and steps. |

## Release decision

The MVP may be called **engineering-complete** only when required code and automated checks pass. It may be advertised as **hardware-validated** only for the exact PC/controller/firmware profiles recorded above after the owner completes the relevant tests.

Do not claim universal x86-64 compatibility, NVMe/ATAPI/NCQ support, Secure Boot support, installed-disk BIOS boot, or automatic ACPI power-off while those capabilities remain unimplemented or unvalidated. AHCI implementation is CI-verified but must remain hardware-unvalidated until the owner records successful tests for the exact controller/drive/firmware profile.

## Immediate engineering follow-ups

1. Owner-validate the AHCI backend on a disposable disk, including real DMA reads/writes, cache flush, persistence after reboot, and shutdown.
2. Improve the built-in editor beyond 32,768 printable-ASCII bytes and consider Unicode LFN support.
3. Complete owner hardware validation of ACPI S5 and restart on the target PC. FADT/DSDT parsing, bounded SCI enable, PM1 register programming, and safe fallback have host coverage; extended GAS handling remains deferred unless the target firmware requires it.
4. Keep the UEFI installer non-destructive and document manual firmware boot-entry creation.
5. Generate the final release ISO only from the reviewed, known-good MVP branch; the owner performs all ISO boot and hardware validation.
