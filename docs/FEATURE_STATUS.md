# EDITEK OS — Evidence-based feature status

This matrix distinguishes source implementation, automated test coverage, and owner-reported manual validation. "Implemented prototype" does not mean production-ready.

## Current MVP development snapshot — 2027-01-01

- The owner-confirmed working desktop recovery point remains build [#2618](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52839731117), source commit `e598fac5b4979ff5959c9b39d884ac3c4adb0573`. The owner confirmed that this build fixed the black-screen regression. Preserve it as the known-good recovery baseline; do not infer that later ISOs have also been boot-tested.
- Active development is on `feat/fat32-file-manager-create-2572`, currently at `3fbdc4ec8f7f17ed0e5c29473c3924f19a41e634`. Post-merge workflows [#3134](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/53040878544) and [#3135](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/53040883374) passed, including host regression tests, kernel compilation, BIOS/UEFI ISO packaging, checksums, and artifact uploads.
- PR [#184](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/pull/184) merged as `e574dc6a2c4740aa4625a4e08b872adabc900d1f`. It adds injected FAT32 data-flush failure coverage and verifies that a failed new-file write does not publish its cluster/size and does not leak the allocated cluster. Workflow [#3117](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/53040101041) passed.
- PR [#185](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/pull/185) merged as `f9f2f3bba6c9a1bb458440237e863ed57632a384`. AHCI now rejects PxTFD.DF as well as PxTFD.ERR after IDENTIFY and DMA/flush commands, independently of PxIS.TFES. Workflows [#3122](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/53040273373) and [#3123](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/53040285359) passed.
- PR [#187](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/pull/187) added direct FLUSH CACHE EXT coverage for PxTFD.DF without PxIS.TFES. Workflow [#3131](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/53040728493) passed; post-merge workflows [#3134](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/53040878544) and [#3135](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/53040883374) also passed.
- PR [#183](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/pull/183) corrected the FAT32 File Manager's stale read-only label; PR [#182](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/pull/182) hardened GPT backup-array boundaries. Both are merged.
- PR [#116](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/pull/116) remains open, draft, and unmerged. It targets `feat/black-screen-recovery-2163`; its head is the active development branch. Do not describe active-branch changes as merged into `main`.
- PR [#117](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/pull/117) remains a separate, divergent proposal and must not be merged blindly. The active branch already contains File Manager copy/cut/paste code; review individual differences before considering any port.
- The current branch includes an initial AHCI SATA DMA block-device path and ACPI S5 shutdown support, but both remain subject to owner validation on target hardware. CI does not boot generated ISOs.
- The owner has requested that generated ISOs not be boot-tested during this engineering workflow; manual ISO and hardware validation remain owner-run release gates.


## Repository and build evidence

| Item | Evidence | What it establishes |
|---|---|---|
| Default branch | [main at 04fc588](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/commit/04fc5881428ebd2f815ab4eaeda8242cd1907515) | Current default-branch source revision; PR #115 is two commits behind this head |
| Mainline build | [Workflow #1930](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52505671356) | Existing automated checks and BIOS/UEFI ISO packaging completed successfully |
| Owner-confirmed desktop baseline | [Workflow #1931](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52520204366), commit `a28b4404cf5e9f1bca8a1bed9f4a51c0974662a2` | Owner reported that this ISO booted to a good desktop |
| Owner-confirmed desktop build | [Workflow #1933](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52533759020), commit `e8350ee80d265addcb94c5d4ae003ac1b626e3a7` | Owner confirmed this build boots to a good desktop |
| Latest owner-confirmed desktop build | [Workflow #1994](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52549994349), commit `21c20f4cb4604ded2e3bbd855f16d95e18a6a102` | Owner confirmed this build boots to a good desktop; its workflow completed successfully |
| Latest owner-confirmed desktop build | [Workflow #1996](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52550956682), commit `bab87f3631f7de4712b7a087c27301ed9749ec4a` | Owner confirmed this build boots to a good desktop; its workflow completed successfully |
| Latest owner-confirmed desktop build | [Workflow #2003](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52552267713), commit `c7b3190dc566cf3f9d7ee46486c34703bbed027f` | Owner confirmed this build is good; workflow completed successfully and produced the BIOS/UEFI ISO plus three native application artifacts |
| Diagnostics follow-up | [Workflow #1995](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52550939741), commit `bab87f3631f7de4712b7a087c27301ed9749ec4a` | Timer diagnostic line endings corrected; all existing workflow steps and ISO packaging completed successfully. ISO not boot-tested by CI |

The #1781 source commit remains preserved on [`rebuild/from-1781`](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/tree/rebuild/from-1781). Workflow success means only that the listed workflow steps passed. No CI workflow boot-tests the ISO.

## Implemented prototype functionality

- Limine-based x86-64 BIOS/UEFI ISO build path and freestanding kernel.
- Framebuffer desktop prototype, basic keyboard/mouse input, and native window-manager state handling.
- Process-owned native windows with drawing and input-event interfaces.
- Native EDITEKX1 executable format and EDITEKP1 package format, package validation, and basic install/launch flows.
- VFS and EDITEKFS v2 persistent storage; legacy ATA PIO plus an initial AHCI SATA DMA block-device path integrated with partition scanning and FAT32.
- Writable FAT32 File Manager operations, including printable-ASCII long-filename creation/rename, file and empty-folder deletion, 32 KiB text editing, and bounded file/folder copy/move operations.
- UEFI installer copy to an existing FAT32 ESP with free-space preflight, read-back verification, fallback-loader preservation, and rollback tests; firmware NVRAM entry creation remains manual.
- Prototype Files, Settings, Diagnostics, Installer, Task Manager, Notepad, ACPI S5 shutdown attempt, and restart functionality.
- Process/thread, syscall, user-heap, and per-application private-data foundations.

These are limited prototype implementations. The README and roadmap describe their current constraints; none should be interpreted as a complete production feature.

## Automated-tested capabilities

The existing `EDITEK OS build` workflow includes host-side checks for:

- Physical memory allocation and invalid frees (`make test-memory`).
- Virtual-memory mapping, translation, unmapping, and permission flags (`make test-paging`).
- CPU feature discovery (`make test-cpu`).
- GDT/TSS validation and interrupt-frame ABI layout (`make test-gdt`, `make test-interrupt-frame`).
- Syscall dispatch, pointer validation, and syscall-entry frame ABI (`make test-syscall`, `make test-syscall-frame`).
- Process/address-space, thread, synchronization, PCI, ACPI, heap, VFS, block-device, EDITEKFS, partition, FAT32, ELF-loader, package, SDK, and window-manager state paths.
- AHCI port discovery, DMA resource allocation/programming/quiesce, PCI bus-master control, command timeout/fail-closed behavior, independent PxTFD.ERR/PxTFD.DF rejection after IDENTIFY and DMA/flush commands, AHCI block-device I/O, and AHCI-to-partition-to-FAT32 persistence (`make test-ahci`, `make test-ahci-dma`, and `make test-ahci-blockdev`).
- FAT32 data-flush failure injection verifies that a failed new-file data flush does not publish its directory-entry cluster/size and that the allocated cluster is reclaimed (`make test-fat32`).
- ACPI FADT/DSDT discovery, bounded static AML `_S5_` extraction, and mockable PM1 soft-off request/fallback paths (`make test-acpi`).

The workflow also builds and validates the kernel and packages a BIOS/UEFI ISO. The interrupt-frame test is an ABI/layout check; it is not an end-to-end hardware interrupt or spurious-interrupt test. The memory and paging tests cover selected host-side paths, not all hardware memory configurations.

## Manually tested by the owner

- The owner reported that the ISO from #1931, built from the #1781 source commit on `rebuild/from-1781`, booted and displayed a good desktop.
- The owner subsequently confirmed build #2618 as the working black-screen recovery baseline; commit `e598fac5b4979ff5959c9b39d884ac3c4adb0573` is the recovery point. Later CI success does not imply later ISOs were manually boot-tested.
- The owner subsequently confirmed #1933, #1994, #1996, and #2003 as good desktop builds in the development conversation. These are owner-reported results, not CI boot-test evidence.
- #2005 was reported as the last successful build workflow at the time, but no separate owner confirmation that its ISO booted to a good desktop is recorded here.

Do not infer manual boot success for any other build from a successful workflow or ISO packaging.

## Incomplete

- Fully interactive desktop and complete application set.
- Production-ready preemptive scheduler, process lifecycle, and fault isolation.
- Complete USB/HID, display, audio, and broad storage-driver support.
- Network stack, supported Ethernet adapters, and Wi-Fi.
- User accounts, complete security model, and comprehensive capability enforcement.
- Complete package browser, publisher authentication/signatures, dependencies, update/rollback, and recovery.
- Production-grade installer, updater, backup, and recovery environment.

## Unsupported or not claimed

- Windows PE `.exe` binary compatibility.
- Universal x86-64 PC or device compatibility.
- General Wi-Fi support.
- Production readiness or safe use on primary computers and important data.

## P0 findings and candidate changes

- The existing workflow is a single sequential job. It has focused host-test steps, kernel compilation, and ISO packaging, but no separate static-analysis job, no explicit job timeout, and no consolidated feature-by-feature test summary. The existing workflow has not been changed and no new workflow has been added.
- The interrupt audit found that the local APIC was configured with spurious vector 0xFF while the IDT did not install a gate for that vector. The P0 branch installs an IDT gate and minimal return stub for vector 0xFF. Per the APIC spurious-interrupt rule, the stub deliberately does not issue an EOI. A host-side IDT descriptor test verifies that the gate is present.
- The same candidate adds CR2 (the faulting linear address) to the serial diagnostics for page-fault exceptions. The interrupt and page-fault diagnostic changes, expanded PMM/VMM boundary tests, CPU null-output test, and VMM allocation rollback regression test all passed the existing build workflow in [#1961](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52542124055). All 48 workflow steps passed, including kernel compilation and BIOS/UEFI ISO packaging. Host CI cannot prove the hardware exception or interrupt path at runtime.
- CPU discovery is x86-64-only and the boot path requires long mode. APIC and NX are optional paths with PIC/PIT and NX-disabled fallbacks respectively; this is the current code behavior, not a promise of broad CPU compatibility.

## P0 coverage completed on the candidate branch

- IDT host tests verify the configured exception gates, timer/input vectors, syscall privilege level, and APIC spurious vector.
- PMM host tests cover HHDM conversion bounds, invalid/empty maps, and arithmetic overflow cases.
- VMM host tests cover root validation, invalid physical addresses and flags, canonical-address edges, invalid unmaps, and rollback of intermediate page-table allocations after forced allocation exhaustion.
- APIC routing tests cover unique I/O APIC GSI ranges, gaps, overlapping ranges, null inputs, and 32-bit upper-bound arithmetic. The APIC initialization path now retains each I/O APIC's MADT-provided GSI base instead of assuming it is zero.
- CPU discovery host tests reject a null output pointer and verify that the unsupported-NX path disables NX page mappings without executing privileged MSR instructions.
- GDT/TSS host tests inspect the loaded descriptor table contents, code/data segment descriptors, 64-bit TSS descriptor base/limit, I/O-map offset, and kernel-stack alignment/canonical-address policy. The privileged LGDT/LTR instructions themselves are stubbed in host tests.
- Source-contract tests inspect syscall and exception assembly save/restore order, stack alignment, dispatch/return sequence, user-entry selectors, all 32 exception-vector stubs, hardware-error-code classification, and common exception-frame cleanup. Clang static analysis is run over GDT/TSS, IDT/interrupt, syscall, and scheduler C sources by an existing workflow-invoked Makefile target. These checks do not execute privileged transitions or prove hardware interrupt delivery.
- The complete branch passed [workflow #1961](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52542124055), including all 48 workflow steps. This is host/build/ISO-packaging evidence only.

## P0 gaps still requiring engineering work

- End-to-end interrupt behavior tests, including controller acknowledgement and spurious-interrupt delivery on supported hardware/virtual-machine configurations. The IDT gate and GSI-range selection are host-tested, but actual controller delivery remains unverified.
- Runtime exception/fault-path validation beyond the serial page-fault address diagnostic and host-side structure tests.
- Complete GDT/TSS and exception initialization/error-path audit.
- A more precise supported CPU/platform contract based on actual owner-validated hardware and virtual-machine targets.
- CI reporting improvements: a feature-level summary and clearer separation of host tests, kernel compilation, and ISO artifact creation. Existing workflow YAML remains unchanged; no new workflow has been added.


## Latest P0 verification update (2026-12-29)

- The syscall-entry and exception-entry assembly source-contract tests are integrated into existing workflow-invoked Makefile targets. Clang static analysis covers GDT/TSS, IDT/interrupt, syscall, and scheduler C sources.
- A boot-initialization-order source-contract test now checks the critical sequence in `kmain()`: interrupts disabled and legacy PIC masked, GDT before IDT, CPU and memory initialization, process/thread managers, scheduler self-tests, timer/preemption, user-mode syscall self-test, and fail-stop handling for critical failures.
- Workflows [#2073](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52591969154) and [#2074](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52591976648) completed successfully with all 48 workflow steps. They include the assembly source-contract checks and Clang static analysis.
- Workflow [#2077](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595208235) is the first run containing the boot-initialization-order check and completed successfully. Follow-up runs [#2079](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595325135), [#2080](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595333000), [#2081](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595351651), [#2082](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595360796), [#2083](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595558371), [#2084](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595564588), and [#2085](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595570255) also completed successfully, each with all 48 steps. PR #115 remains unmerged and is 85 commits ahead / 2 behind current main; the divergence needs review before any merge.
- These checks inspect source structure and host-side behavior only. They do not execute privileged transitions, boot the ISO, prove controller delivery/EOI behavior, or validate nested hardware timer preemption. The owner remains responsible for later ISO boot and hardware validation.


## Latest repository evidence refresh (2026-12-29)

- Workflows [#2083](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595558371), [#2084](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595564588), [#2085](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52595570255), [#2086](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52596052741), [#2087](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52596060780), and [#2088](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52596074840) completed successfully with all 48 steps.
- The two commits by which `main` advanced beyond the PR base add and then remove the same APIC route test file; the net change is zero files. This is branch-history divergence, not a missing lasting source change. PR #115 remains unmerged and unrebased pending review.
- Host-side checks and ISO packaging remain distinct from owner boot validation and hardware interrupt testing.

## MVP-1 storage evidence refresh (2026-12-30)

- [Workflow #2435](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52811606261) adds persistent-VFS regression coverage proving failed metadata writes roll back in-memory rename, move, edit, and delete state. The workflow passed.
- [Workflows #2436](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52811793935) and [#2437](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52812090874) passed after the partition inventory was updated to show the ATA device path, physical-disk capacity, and partition capacity.
- [Workflows #2438](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52812225044) and [#2439](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52812231822) passed with ATA IDENTIFY model-string decoding and model retention. The model is now included in the partition inventory.
- Initial model-display test runs [#2440](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52812243879) and [#2441](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52812271517) failed because the host test fixture zero-filled unused IDENTIFY words instead of using ATA's space-padded string representation. [#2442](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52812444268) corrected the fixture and passed; [#2443](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52812452808) and [#2444](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52812539578) passed with the corrected UI layout and capacity formatting.
- These improvements strengthen ATA disk identification and persistent-VFS failure evidence. They do **not** add an AHCI or NVMe block driver: those controllers remain diagnostic-only, while usable physical storage remains limited to legacy ATA PIO compatibility/ISA paths.
- All listed checks are host tests, kernel compilation, and ISO packaging. The generated ISOs have not been boot-tested in CI or by this work session; owner-led hardware validation remains required.

## MVP-1 safety and read-only fallback evidence (2026-12-30)

- [#2446](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813048080), [#2447](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813063096), and [#2448](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813206060) passed with VFS storage rejecting devices without write/flush capabilities.
- [#2449](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813327810) and [#2450](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813335343) passed with read-only partition views advertising no write callback.
- [#2451](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813392380), [#2452](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813398791), and [#2453](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813405390) passed with ATA write-cache persistence policy checks. A disk with a possibly active write cache and no supported flush command is no longer exposed as writable.
- [#2454](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813414027) and [#2455](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52813533663) passed with read-only partition fallback and an explicit boot diagnostic for disks restricted to read-only mode.
- This completes the current automated engineering baseline for the legacy ATA PIO profile. AHCI/NVMe remain unsupported as usable storage paths; no ISO boot or physical-hardware validation was performed by CI.

## MVP-2 File Manager evidence refresh (2026-12-30)

- [#2460](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52814633800) passed after the editor helper declaration-order correction.
- [#2461](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52815046822) and [#2462](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52815124459) passed with cursor navigation, wrapped multiline editing, and automatic cursor visibility.
- [#2465](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52815543446) passed with case/punctuation input and the maximum-size 1,024-byte multiline persistence regression.
- [#2466](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52815801794), [#2467](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52816009823), and [#2468](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52816144532) passed with file type/byte-size information, refresh handling, clearer save errors, and FAT32 preview refresh guidance.
- Intermediate [#2458](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52814478242), [#2459](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52814570888), [#2463](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52815320625), and [#2464](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52815429587) failed during kernel compilation because helper declarations/keyboard modifier references were introduced before their declarations. Corrections landed in #2460 and #2465; the corrected workflows passed.
- The engineering baseline covers host-side persistence and kernel/ISO builds only. CI does not test the File Manager GUI at runtime, and no ISO was boot-tested in this work session.

## MVP-3 storage setup and partition identification evidence (2026-12-30)

- [#2471](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52816543148) and [#2472](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52816583438) passed after the installer UI was relabelled as storage setup and stopped claiming that formatting a data partition installs a bootable OS.
- [#2479](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817213272) passed after freestanding filesystem-label initialization was changed from libc `memset` to an explicit loop.
- [#2480](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817383026) and [#2481](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817392531) passed with EDITEKFS V2 header probing on read-only devices and explicit filesystem/read-only labels in partition lists.
- This is partition-identification and safe-storage-preparation work only. The current ISO still has one direct Limine kernel entry; no bootloader/kernel installation to disk or installed-disk boot path exists yet.

## MVP-3 Limine startup choices evidence (2026-12-30)

- [#2484](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817797721) and [#2485](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817805275) passed with the Limine executable-command-line request and two menu entries: Live Desktop (default) and Storage Setup (Data Volume Only).
- [#2486](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817952121) and [#2487](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52817956801) passed with a standalone exact-token boot-mode parser and host tests.
- [#2488](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52818012817), [#2489](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52818021194), [#2490](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52818032921), and [#2491](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52818037404) passed after the kernel adopted the tested parser and CI began running both parser and Limine-config checks.
- Selecting Storage Setup opens the storage preparation app automatically. It does not install boot files or create an installed-disk boot path.

## MVP-3 startup mode follow-up evidence (2026-12-30)

- [#2495](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52818525065) passed with static assertions that the default Limine entry is Live Desktop, the storage setup entry opens the storage setup application, and the five-second selection timeout is configured.
- [#2496](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52818712683) passed after the File Manager made clear that physical partition inventory is scanned at boot and a reboot is required to rescan it.

## MVP-3 FAT32 write foundation evidence (2026-12-30)

- [#2508](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52824071510) passed with allocation and persistence of growing file writes, including empty-file creation, multi-cluster allocation, remount readback, and failure cleanup.
- [#2511](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52824681035) passed with nested FAT32 directory creation, correct `.`/`..` entries, nested short-name file creation, and a freestanding kernel link.
- [#2512](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52824964513) passed with extension of existing file chains, persistence after remount, and safe handling of uncertain directory-metadata write failures.
- FAT32 creation currently supports short 8.3 names only. The installer still needs LFN creation for `limine.conf`, directory-chain extension, live-ISO module access, ESP identification, and the actual copy/verification flow.

## MVP-3 LFN and EFI System Partition identification evidence (2026-12-30)

- [#2515](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52825821971) passed with one-entry ASCII LFN creation up to 13 characters, including the `limine.conf` filename, file writing, remount, and content readback.
- [#2516](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52826323252) passed with exact GPT EFI System Partition type-GUID detection and MBR type 0xEF detection. The partition list now labels detected FAT32 ESPs distinctly, without making them writable through the current UI.
- Still not implemented: automatic ESP selection, internal Limine module requests, copy/install workflow, firmware boot-entry registration, and installed-disk boot validation.

## MVP-3 UEFI installer UI integration evidence (2026-12-30)

- [#2523](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52827396712) passed host-side mock-disk tests for non-destructive ESP installation: UEFI loader, kernel, and `limine.conf` creation, readback verification, duplicate-target refusal, and rollback of a failed first file write.
- [#2524](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52827590157) passed with the ISO builder including the FAT32-compatible `EDITEK-K.ELF` kernel filename and Limine config using that path.
- [#2525](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52827768853) passed with the Storage Setup UI wired to the installer, writable ESP-only selection, explicit no-format confirmation, and manual firmware-entry messaging.
- The installer writes `EFI/EDITEK/BOOTX64.EFI`, `BOOT/EDITEK-K.ELF`, and root `limine.conf`. It does not write NVRAM boot entries, does not install BIOS boot stages, and has not been tested by booting the ISO or installed disk.

## MVP-3 directory growth and payload validation evidence (2026-12-30)

- [#2530](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52828390599) passed with FAT32 directory-chain extension when a directory is full. Tests cover a regular file created in a new cluster and an LFN/short-entry pair split across the old tail and the new cluster.
- [#2531](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52828608901) passed with installer preflight validation for x86-64 ELF kernel files, x86-64 PE32+ UEFI loader files, and Limine config content pointing to `/boot/EDITEK-K.ELF`.
- Invalid kernel and configuration payloads are rejected before disk writes; an additional invalid-PE regression check is included in the follow-up.

## MVP-3 free-space preflight evidence (2026-12-30)

- [#2535](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829262920) passed with `fat32_count_free_clusters()`, which scans the active FAT by sector, and an installer preflight that reserves data clusters plus directory-growth capacity before writing.
- [#2536](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829296049) passed with a simulated full ESP. The installer rejected the target and the test confirmed the partition image remained byte-for-byte unchanged.

## MVP-3 UEFI installer implementation update (2026-12-30)

- The Limine menu entry is now labelled **UEFI Installer**, matching the actual Storage Setup behavior.
- The installer now includes FAT32 free-space preflight, one-entry ASCII LFN support for `limine.conf`, directory-chain extension, x86-64 ELF/PE32+ payload validation, and fresh-mount readback verification.
- [#2535](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829262920), [#2536](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829296049), and [#2538](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829618986) passed with free-space preflight, low-space no-write behavior, and post-install remount verification.
- The remaining release gate is manual validation of the ISO and installed UEFI boot path on a disposable test disk. No ISO boot testing has been performed by CI.

## UEFI installer payload and firmware limitation evidence (2026-12-30)

- [#2543](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52829923174) passed with strict x86-64 PE32+ validation requiring the EFI application subsystem (10); invalid subsystem, wrong machine, and short optional-header cases are rejected before disk writes.
- [#2544](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830033544) and [#2545](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830052681) passed with a visible Secure Boot unsupported warning and static regression coverage.
- The installer still does not create UEFI NVRAM variables. The user must add/select the documented EFI/EDITEK/BOOTX64.EFI path in firmware. Secure Boot and installed-disk BIOS boot remain unsupported.

## MVP-4 Settings and Diagnostics evidence (2026-12-30)

- Diagnostics renders CPU vendor/family/model, NX support, ATA PIO device count, partition/FAT32 volume counts, EDITEKFS readiness, and PCI IDE/AHCI/NVMe detection state. [#2552](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830742339), [#2553](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830875754), and [#2554](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52830882304) passed.
- Settings reports actual framebuffer resolution/format and keyboard/mouse detection/input mode; it explicitly states that no user-adjustable controls are currently available. [#2556](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52831025318) passed.
- Shutdown/restart and owner validation of keyboard/mouse remain incomplete.


## MVP-4 confirmed power controls and storage flush evidence (2026-12-30)

- The desktop exposes F8 Shutdown and F9 Restart with an Enter confirmation and Escape cancellation overlay. Confirmation keystrokes are captured by the power dialog and not delivered to open applications.
- Before either transition, the kernel flushes every writable physical ATA device through its block-device flush callback. Read-only disks are skipped; missing or failed flush callbacks block the transition.
- Host regression cases cover no devices, invalid null device lists, read-only media, missing flush support, successful flush, failed flush, and attempting all writable devices.
- Shutdown flushes writable disks and attempts a bounded ACPI S5 soft-off using discovered static AML `_S5_` metadata and validated legacy PM1 control ports; unsupported or failed cases fall back to a safe CPU halt and manual power-off instruction. Restart retains the legacy 8042 controller reset request after successful flush.
- ACPI discovery, `_S5_` extraction, bounded SCI enable, PM1 programming, and safe fallback have host-side regression coverage. When an extended PM1 GAS address is advertised, the current driver disables the legacy-port shutdown path rather than using potentially stale legacy addresses; extended GAS access is not implemented. Actual electrical power-off and restart behavior still require owner validation on the target firmware.
- Source and tests: `src/power.c`, `src/acpi.c`, `src/power.h`, `src/acpi.h`, `tests/power_test.c`, `tests/acpi_test.c`, and `tests/boot_init_order_test.py`. CI does not boot-test an ISO.


## MVP-2 FAT32 File Manager write-operation follow-up (2026-12-30)
- FAT32 short-name (8.3) rename is now implemented for entries without LFN records; collision checks, stale-entry checks, protected-entry checks, and read-only checks are included. LFN rename is deliberately refused.
- Workflows [#2602](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52838016511) and [#2603](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52838143053) passed with rename collision tests, long-filename refusal tests, parent-directory allocation validation, kernel build, BIOS/UEFI ISO packaging, checksums, and artifact upload. The File Manager exposes M rename and D delete directly from the selected FAT32 directory-list entry; the rename input screen is separate from preview, and delete confirmation is available for files and empty folders.
- Workflow [#2615](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52839021214) passed after adding regular-file and directory rename coverage. The complete host test suite, kernel build, BIOS/UEFI ISO packaging, checksum generation, and artifact uploads all succeeded. The ISO was not boot-tested.
 Earlier test runs #2599–#2601 exposed an invalid LFN test fixture; it was isolated on a fresh test volume and the corrected tests passed.

- Empty FAT32 directory deletion is now implemented with explicit confirmation. The operation rejects non-empty, root, read-only, protected, stale, and invalid directory entries; host tests verify non-empty refusal and cluster release. Workflow [#2589](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52836816149) passed, including host regression tests, kernel compilation, BIOS/UEFI ISO packaging, checksums, and artifact upload. The ISO was not boot-tested.


- File Manager now exposes writable FAT32 folder/file creation, bounded ASCII text editing, and explicit-confirmation deletion of regular files. Read-only volumes remain protected from these operations.
- The UI uses existing FAT32 create/write/delete primitives; the underlying filesystem tests remain the host-side evidence for those operations. The UI integration itself is compile/build-verified only, not interactively ISO-tested.
- [Workflow #2578](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52835283691) passed with kernel compilation and BIOS/UEFI ISO packaging. The generated ISO was not boot-tested.
