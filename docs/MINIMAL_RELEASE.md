# EDITEK OS — Minimal Real-PC Release (MVP)

## Product decision

The first public-use target is a **small, dependable EDITEK OS release for a narrowly documented set of x86-64 PCs**. It is not necessary to finish every feature in the long-term roadmap before this first release.

The MVP must be useful for basic local-computing tasks. A feature is included only when its end-to-end behavior is implemented, covered by automated checks where practical, and manually validated on the declared target hardware by the project owner. A successful build or ISO packaging job is not proof of hardware support.

## MVP scope — required

### 1. Boot and startup
- Boot from removable installation media on the explicitly supported BIOS and/or UEFI configurations.
- Provide a clear startup/boot choice where the platform supports it (for example, try the live environment or start the installer).
- Display useful startup errors and diagnostics instead of silently hanging.
- Boot the installed system from its target disk after installation.
- Document the exact firmware settings and hardware configuration that were validated.

### 2. Disk and persistent storage
- Detect and identify supported physical storage devices and report capacity and controller/path.
- Discover supported partition tables with strict bounds checking.
- Clearly distinguish the live/installation media, source disks, and destination disk.
- Mount the documented filesystem read/write and preserve data after a full power-off/reboot.
- Handle absent disks, unsupported controllers, read/write failures, full storage, and corrupt metadata without silently reporting success.
- Never format, repartition, or overwrite a disk during discovery or normal boot.
- Any installation/format action must show the exact target and an explicit destructive-operation confirmation.

### 3. File Manager
- Browse the system's mounted volumes, directories, and files.
- Navigate into folders and back to parent folders.
- Create folders and files; open and edit supported text files.
- Copy, move, rename, and delete supported files and folders.
- Display useful file/volume information and clear operation errors.
- Refresh the view after changes and preserve changes across reboot.
- Keep package/executable metadata protected from accidental editing or deletion where required.

### 4. Basic desktop and input
- Reach a usable desktop after boot.
- Keyboard and mouse input work on the documented target.
- Start menu/taskbar can open and switch between included applications.
- Windows can be focused, moved, resized, minimized, restored, and closed.
- The desktop remains responsive while basic included applications are used.

### 5. Essential system controls
- Settings expose only controls that actually work.
- System information and diagnostics report detected hardware and storage state.
- Shutdown and restart use a documented, safe path; if firmware power-off is unsupported, the UI must say so and provide a safe halt behavior.
- Installer identifies the selected destination and verifies installation before reporting success.

### 6. Native application baseline
- The documented EDITEK native executable/package format can install, launch, and uninstall a small set of included applications.
- Include at least a basic text editor and file manager.
- Failed or incomplete application installs must not leave a package marked as installed.

## Explicitly deferred until later updates

These are not MVP blockers unless a chosen target PC requires them for basic operation:
- Wi-Fi, Bluetooth, audio, and broad networking.
- A software store, automatic update service, and advanced package dependency management.
- Advanced graphics, gaming, and accelerated GPU drivers.
- Multiple user accounts, enterprise policy, and advanced security UI.
- Broad USB device support and universal PC compatibility.
- Large collections of built-in applications.

Security and safe storage behavior are not deferred: the MVP still needs basic memory/process boundaries, validated system calls, conservative disk handling, and safe failure behavior.

## Initial hardware contract

The first release must name a **specific tested hardware profile**, not claim compatibility with every x86-64 PC. The current storage stack supports legacy ATA PIO compatibility/ISA paths and an initial AHCI SATA DMA path. The AHCI path discovers the first AHCI 1.0 PCI controller, performs bounded BIOS/OS handoff when advertised, enables AHCI mode, scans active SATA ports, allocates address-width-safe DMA buffers, quiesces implemented ports, programs command-list/FIS bases, starts FIS reception, and issues IDENTIFY plus serialized LBA48 READ DMA EXT, WRITE DMA EXT, and cache-flush commands. Successfully identified AHCI disks are registered with the common block-device interface used by partition scanning, FAT32, VFS, and shutdown flushing. The AHCI implementation currently supports only 512-byte logical sectors and LBA48 devices, uses command slot zero with polling (no NCQ or interrupts), transfers at most eight sectors per command, initializes only the first discovered AHCI 1.0 controller, and does not support ATAPI, NVMe, or advanced controller recovery. Controllers without 64-bit DMA are constrained below 4 GiB; the physical allocator is limited to 64 GiB. Legacy ATA PIO remains a fallback when a compatible path is exposed. AHCI and ATA CI results are not physical hardware validation: the owner must validate the exact controller, drive, firmware, persistence, cache flush, reboot, and shutdown behavior on a disposable disk before advertising that hardware profile as supported.

A BIOS/UEFI bootable ISO means both boot paths are packaged; it does not prove that every PC firmware can boot them. List BIOS and UEFI support separately with the exact owner-validated test configuration.

## Release gates

### Engineering gate (automated)
- Host tests cover disk discovery, partition bounds, block I/O failures, filesystem metadata validation, create/read/write/rename/move/delete, and persistence logic.
- Kernel and native applications compile cleanly with warnings treated as errors for project-owned code.
- The existing CI workflow continues to run its current checks and package the ISO. Do not add a new workflow or change workflow YAML as part of this MVP definition.
- CI does not boot or test generated ISOs. ISO and hardware testing remain the project owner's responsibility.
- Artifacts include checksums and a clear build/commit identifier.

### Owner validation gate (manual, not performed by CI)

Use a **spare, disposable test disk**. Do not use a primary operating-system disk or important data for installation or write tests.

1. Record the CPU, motherboard/system model, firmware version and mode, storage controller mode, drive model/capacity/logical-sector size, RAM, and display configuration.
2. Boot the live ISO in UEFI mode. Test BIOS mode separately before advertising BIOS live-boot support. Confirm the desktop and Diagnostics app start without boot errors.
3. Test keyboard and mouse input, window focus/movement/closing, taskbar switching, Settings, Diagnostics, and the included native applications.
4. Confirm that the storage inventory identifies the expected physical disk and partitions. Verify that simply booting and browsing does not modify existing partitions.
5. On disposable FAT32 test partitions, browse folders, create short and long-named files/folders, edit a small printable-ASCII text file, rename short and long names within supported slot limits, delete regular files, and delete empty folders. Confirm that deleting a non-empty folder is refused and that deleted LFN slots can be reused.
6. Reboot and confirm that the created and edited test data persisted. Also confirm that read-only or unsupported storage is clearly identified and is not reported as writable.
7. On a disposable GPT disk only, run the UEFI Installer against a writable FAT32 EFI System Partition. Confirm the installer identifies the correct target, requests confirmation, does not format it or overwrite existing files, installs `EFI/BOOT/BOOTX64.EFI` only when that fallback path is unused, preserves any existing fallback loader, and verifies all newly copied boot files.
8. Try booting through the standard `EFI/BOOT/BOOTX64.EFI` fallback path. If firmware does not launch it automatically, add/select `EFI/EDITEK/BOOTX64.EFI` in firmware, then boot the installed system. Record which path the firmware launches.
9. Test restart and shutdown after storage writes. Confirm shutdown flushes writable disks, attempts ACPI S5 when supported, and falls back to safe halt/manual power-off when unsupported; verify actual power-off on target firmware.
10. Save the results, including any failure logs and the exact device/controller/firmware combination. Repeat for each hardware profile that will be advertised.

Do not advertise the MVP as suitable for a primary computer or important data until the owner has completed the relevant safety, installation, recovery, and hardware validation.

## Implementation order

1. **MVP-0: Scope and evidence** — maintain this contract and an honest feature/evidence matrix.
2. **MVP-1: Storage foundation** — supported-controller inventory, disk/partition identification, safe mount selection, write/error handling, and persistence regression tests.
3. **MVP-2: File Manager** — complete volume navigation and safe file/folder operations over persistent storage.
4. **MVP-3: Boot and installer** — explicit startup choices, safe destination selection, install verification, and installed-disk boot configuration.
5. **MVP-4: Desktop essentials** — reliable keyboard/mouse, app switching, Settings/Diagnostics, shutdown/restart.
6. **MVP-5: Release hardening** — owner hardware validation, supported-hardware documentation, release notes, checksums, and recovery guidance.

The long-term roadmap remains active after the MVP. Deferred features should be added through later, compatible updates rather than blocking the first useful release.

## MVP-1 implementation status (2026-12-31)

The storage engineering path now includes legacy ATA PIO fallback and an initial AHCI SATA DMA backend. This is host/build-verified implementation evidence; physical hardware validation remains outstanding.

- PCI inventory distinguishes IDE compatibility-mode, AHCI, and NVMe controllers.
- AHCI supports the first discovered AHCI 1.0 controller, bounded BIOS/OS ownership handoff, safe ABAR MMIO mapping, active SATA port discovery, contiguous DMA resource allocation with 32-bit/64-bit address limits, port quiescing, DMA base programming, FIS reception, and IDENTIFY.
- AHCI READ DMA EXT, WRITE DMA EXT, and FLUSH CACHE/FLUSH CACHE EXT commands are serialized through slot zero with bounded polling and a maximum of eight 512-byte sectors per command.
- Identified 512-byte logical-sector LBA48 SATA devices are registered with the common block-device API and flow through existing partition scanning, FAT32, VFS, and power-off flush paths.
- AHCI write access is disabled when a write cache may be active but the drive advertises no supported flush command. Unsupported logical sector sizes, non-LBA48 disks, and unsupported controller/device types are not registered through AHCI.
- ATA PIO remains the fallback for legacy IDE/ISA-compatible disks. NVMe remains diagnostic-only.
- Host tests cover PCI memory/bus-master controls, MMIO mapping, bounded HBA handoff, port discovery/quiescing, DMA allocation/rollback, IDENTIFY, DMA reads/writes/flush, and block-device integration.
- CI builds the kernel and BIOS/UEFI ISO artifacts. Generated ISOs are not boot-tested by CI; the owner must test the actual release ISO and validate physical AHCI hardware.
- See [AHCI storage support](AHCI_STORAGE.md) for the exact support limits and validation requirements.

**Still outstanding:** physical hardware validation on the declared PC/firmware/storage profile, and advanced AHCI features/error recovery. NVMe, ATAPI, NCQ, interrupts, hot-plug, and multiple AHCI controllers are deferred.

## MVP-2 File Manager implementation status (2026-12-31)

The File Manager now has writable FAT32 operations alongside the persistent EDITEKFS/VFS path. The current engineering evidence covers host filesystem tests and kernel/ISO build validation; it does not yet prove graphical behavior on physical hardware.

- Browse EDITEKFS/VFS, detected physical partitions, and mounted FAT32 directories with paging.
- Create FAT32 regular files and directories with printable ASCII long names up to 255 characters (multi-slot LFN records); Unicode LFN names are not supported.
- Rename existing FAT32 LFN entries in place when the replacement fits the current slots; when more slots are needed, relocate the directory record while preserving the original data cluster chain and metadata. Names up to 255 printable ASCII characters are supported. Unicode LFN names are not supported. Short-name 8.3 rename remains supported.
- Delete FAT32 regular files and empty directories, reclaiming validated LFN slots even when the record crosses a directory-cluster boundary. Non-empty directory deletion remains protected.
- Copy and move regular files between FAT32 volumes and EDITEKFS using P (copy), X (cut/move), and V (paste). FAT32-to-FAT32 file copies stream sectors; transfers involving EDITEKFS are limited to 16 MiB per file.
- Recursively copy/move FAT32 folders between FAT32 directories/volumes, including nested files and folders, with an eight-level depth limit, descendant-copy protection, and read-only preflight before source deletion. Folder transfers between FAT32 and EDITEKFS are supported in both directions, with an eight-level depth limit and 16 MiB per-file limit. FAT32-to-EDITEKFS imports reject nested names longer than the EDITEKFS 24-character name limit.
- EDITEKFS/VFS retains recursive copy/cut/paste and confirmed recursive deletion. FAT32 and EDITEKFS text editing supports printable ASCII up to 32,768 bytes (32 KiB).
- Preview supported printable text, identify binary/non-printable files, show file type and exact byte size, and surface operation/storage errors.
- Host tests cover multi-slot and 255-character LFN create/list/remount, LFN rename including slot-expanding relocation and deletion/reuse, long folder create/delete/recreate, FAT32-to-FAT32 file copy across two independent block devices, recursive nested directory copy/move with read-only preflight, and 32 KiB EDITEKFS/FAT32 text-file persistence. Workflow #2706 passed the original 8 KiB editor tests; workflow #2735 passed the expanded 16 KiB persistence regression, kernel build, BIOS/UEFI ISO creation, checksums, and artifact uploads. Workflow #2713 passed the cross-filesystem folder-transfer integration build, BIOS/UEFI ISO creation, checksums, and artifact uploads.

**MVP-2 engineering status:** the core File Manager implementation is in place and has host/CI coverage for the operations listed above. The 32,768-byte printable-ASCII editor limit, ASCII-only FAT32 long names, and the 24-character EDITEKFS name limit are accepted MVP constraints; larger editor files and Unicode names are deferred beyond the first MVP rather than release blockers. The remaining MVP-2 acceptance gate is owner-led runtime validation of FAT32 create/rename/delete, file/folder P/X/V transfers in both directions, graphical interaction, and persistence on a disposable disk. CI compiles/packages the UI but does not exercise graphical interactions or boot the ISO.

## MVP-3 boot and installer status (2026-12-30)

**Partially implemented: UEFI file installation is now wired into the installer UI.** The Limine menu offers **Live Desktop** and **UEFI Installer** choices and passes an explicit mode. In the UEFI Installer, the user can select only a writable FAT32 partition identified as an EFI System Partition (GPT ESP GUID or MBR type 0xEF). After explicit confirmation, the installer creates/reuses `EFI/EDITEK`, `EFI/BOOT`, and root `BOOT`; copies the Limine UEFI executable to `EFI/EDITEK/BOOTX64.EFI`; and, only when unused, also installs it at the standard fallback path `EFI/BOOT/BOOTX64.EFI`. An existing fallback loader is preserved and never overwritten. The installer copies the kernel to `/boot/EDITEK-K.ELF` and writes `/limine.conf`. It reads each newly written file back and verifies its contents. It does not format the ESP or replace existing target files. It does not write firmware NVRAM boot variables; firmware may launch the fallback path automatically, otherwise the user must add/select the `EFI/EDITEK/BOOTX64.EFI` entry. This UEFI path has passed host-side mock-disk tests and CI builds, but has **not** been boot-tested on physical hardware.

The UI is now labelled **EDITEK UEFI INSTALLER**. It only accepts a writable FAT32 EFI System Partition, explicitly confirms a non-formatting file copy, and reports **FILES VERIFIED - TRY EFI/BOOT FALLBACK OR ADD EFI/EDITEK ENTRY** after a successful copy and fresh-mount verification. It does not claim to create the firmware boot entry.

**FAT32/UEFI installer foundation:** host-tested primitives create 8.3 files and multi-entry printable-ASCII LFNs up to 255 characters (including `limine.conf`), directories with valid `.`/`..` entries, and new clusters for full directories. Unicode LFN creation remains unsupported; LFN rename can relocate directory records when a replacement needs additional slots. File writes allocate/link multi-cluster chains, flush data before publishing metadata, and support cleanup after failed writes. The installer identifies GPT ESP GUIDs and MBR type 0xEF, accepts only writable FAT32 ESPs, preflights free space, validates x86-64 ELF/PE32+ payloads and the Limine kernel path, copies the bootloader to the EDITEK path and the standard fallback path when unused, preserves existing fallback loaders, copies the kernel/config without formatting or replacing existing files, and verifies newly written files again after a fresh FAT32 mount. Workflow #2729 passed fallback install/preservation and rollback regression tests; merged-branch workflow #2730 also passed host regressions, kernel build, BIOS/UEFI ISO creation, checksums, and artifact uploads. Unicode LFN creation remains unsupported. FAT32 LFN creation, slot-expanding rename relocation, deletion cleanup, and long-name directory creation now have host regression coverage.

- [#2471](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52816543148) and [#2472](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52816583438) passed with the corrected storage-setup wording.
- [#2479](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817213272), [#2480](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817383026), and [#2481](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817392531) passed with filesystem identification, read-only EDITEKFS V2 probing, and filesystem labels in the installer/File Manager.
- Intermediate [#2473–#2478](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions) failed because the freestanding kernel cannot call libc `memset`; the filesystem-label initialization was changed to a local loop and verified by #2479.


- The live/storage-setup menu and exact-token command-line parser passed [#2484–#2491](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions); host tests cover missing, live, storage-setup, whitespace, and lookalike command-line tokens.

- [#2495](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52818525065) passed with static checks that the default menu entry is Live Desktop, the storage setup command-line mode opens the storage setup app, and the menu timeout/default are present. [#2496](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52818712683) passed with accurate boot-time-only partition rescan messaging.

- [#2511](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52824681035) passed with nested FAT32 directory creation, correct `.`/`..` metadata, short-name file creation in nested directories, and kernel linking without libc struct-copy dependencies. [#2512](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52824964513) passed with file-chain growth, remount persistence, and allocation/metadata rollback tests.

- [#2515](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52825821971) passed with an ASCII one-slot LFN writer (up to 13 characters), including create/list/write/remount/readback of `limine.conf`. [#2516](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52826323252) passed with GPT EFI System Partition GUID and MBR type 0xEF identification, surfaced as an `EFI ESP RO` partition label.

- [#2525](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52827768853) passed after the Storage Setup UI was wired to the non-destructive UEFI installer and restricted to writable FAT32 ESPs. CI builds the ISO but does not boot-test it.

- [#2530](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52828390599) passed with directory-chain growth for full FAT32 directories, including an LFN/short-entry pair split across a cluster boundary. [#2531](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52828608901) passed with validation of x86-64 ELF kernels, x86-64 PE32+ UEFI loaders, and the expected installed kernel path in `limine.conf`.

- [#2535](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829262920) passed with an active-FAT free-cluster counter and a conservative installer space preflight. [#2536](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829296049) passed with a low-space ESP test proving the installer rejects the target before modifying it.
- [#2543](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829923174) passed after the UEFI payload validator was tightened to require an x86-64 PE32+ EFI application (subsystem 10), rather than accepting any x86-64 PE32+ image. The test rejects non-EFI subsystems, wrong machine types, and undersized optional headers. The earlier #2542 run failed because its fixture had not yet been updated to represent an EFI application; #2543 corrected the fixture and passed.
- [#2544](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830033544) and [#2545](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830052681) passed with an explicit Secure Boot unsupported warning in the installer UI and a regression check for that warning.

**Remaining MVP-3 work:** manually validate the ISO and installed UEFI path on the documented legacy-ATA target using a disposable test disk, confirm firmware can launch `EFI/BOOT/BOOTX64.EFI` or the EDITEK-specific path, and record the results. The installer does not create UEFI NVRAM boot variables. Secure Boot and installed-disk BIOS boot remain unsupported/deferred. CI and mock-disk tests do not prove that the ISO or installed system boots on hardware.

## MVP-4 desktop essentials status (2026-12-30)

**Partially implemented.** The Diagnostics app now reports detected CPU vendor/family/model and NX support, ATA PIO disk count, partition count, FAT32 volume count, EDITEKFS readiness, PCI IDE/AHCI/NVMe detection with explicit driver limitations, and whether validated ACPI S5 table/legacy PM1 metadata is available. It explicitly warns that firmware power-off is not guaranteed by table discovery alone. The Settings app reports actual framebuffer resolution, framebuffer format, keyboard IRQ/polling state, and mouse detection; it does not expose nonfunctional adjustment controls. Host/static CI checks verify that these panels are populated from live kernel state. This does not yet complete MVP-4: confirmed shutdown/restart controls flush writable disks; shutdown now attempts a bounded ACPI S5 request when validated legacy PM1 metadata is available and otherwise falls back to safe halt/manual power-off. Owner-validated keyboard/mouse and power behavior remain outstanding.

- [#2552](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830742339) passed with static checks for live storage diagnostics.
- [#2553](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830875754) and [#2554](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830882304) passed with CPU vendor/family/model and NX capability reporting in Diagnostics.
- [#2556](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52831025318) passed with Settings reporting actual display resolution, framebuffer format, keyboard input mode, and mouse detection without presenting fake controls.


## MVP-4 power controls update (2026-12-30)

The desktop now exposes confirmed **F8 Shutdown** and **F9 Restart** actions. Both actions first flush every writable physical ATA device. Read-only devices are skipped; a writable device with no flush callback or a failed flush blocks the transition and displays an error. The flush coordinator has host tests for empty device lists, read-only media, missing flush support, successful flush, failed flush, and attempting all writable devices.

- Shutdown flushes all writable disks, then attempts ACPI S5 when a valid static `_S5_` package and legacy PM1a control port are available. If SCI is disabled, it sends the FADT ACPI-enable command and polls SCI_EN with a strict bound before programming PM1b then PM1a. Missing/unsupported metadata, failed I/O, or an SCI-enable timeout falls back to a safe halt with a manual power-off instruction. A firmware that ignores the S5 request also falls back to a safe halt after a bounded wait.
- Restart requests a reset through the legacy 8042 keyboard controller after successful storage flushing. If that reset path is unavailable, the system reports that it could not restart and remains safely halted/available for manual power-off.
- Both actions require Enter confirmation and can be cancelled with Escape. The confirmation overlay captures keyboard input so other applications do not receive the confirmation keystrokes.
- Host/static regression coverage includes `tests/power_test.c`, `tests/acpi_test.c`, and `tests/boot_init_order_test.py`. ACPI tests mock port I/O and verify bounded SCI enable, PM1 register values, and safe failure paths. CI/build success is not a substitute for owner testing of keyboard shortcuts, firmware S5 behavior, the controller reset path, or physical power behavior.

 
## ACPI shutdown groundwork update (2026-12-31)

ACPI discovery now validates the FADT and referenced DSDT checksums, extracts static AML `_S5_` sleep-type values, and records bounded legacy PM1a/PM1b control ports plus the SMI command/ACPI-enable fields when present. Host tests cover malformed AML package lengths, supported integer encodings, missing DSDT, short FADT tables, and out-of-range I/O ports.

The initial discovery-only stage has been superseded by the ACPI S5 request implementation described below. Extended Generic Address Structure (GAS) PM1 control registers remain unsupported, and actual firmware power-off still requires owner validation.


## ACPI S5 power-off implementation update (2026-12-31)

The confirmed shutdown action now attempts ACPI S5 after every writable disk has flushed successfully. ACPI discovery validates the FADT and DSDT, parses a static AML `_S5_` package, and records legacy PM1a/PM1b control ports and the optional SMI ACPI-enable command. If SCI_EN is clear, the kernel issues the enable command and polls with a bounded loop. It then writes the SLP_TYP/SLP_EN fields to PM1b (when present) and PM1a. The I/O logic is isolated behind callbacks and host-tested without executing privileged instructions.

If the required metadata is missing, the enable command is unavailable, an I/O callback fails, SCI_EN does not become set within the bound, or firmware does not power off after the request, EDITEK falls back to safe halt and instructs the user to use the physical power button. Legacy FADT System-I/O PM1 blocks are supported; extended GAS PM1 blocks are not. Actual S5 behavior remains unverified on physical hardware and must be tested by the owner on the target PC.
