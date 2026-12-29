# EDITEK OS — Engineering Backlog

This backlog turns the unified product requirements in [ROADMAP.md](ROADMAP.md) into reviewable engineering work. It is an engineering plan, not a claim that the listed features are already implemented.

## Current verified snapshot

The default branch `main` has advanced to `04fc5881428ebd2f815ab4eaeda8242cd1907515` (two commits beyond PR #115's base `68383a5d8f2cfe852c610003b6ae87d3d781cea7`). The owner-confirmed bootable desktop baseline is #1781 at `a28b4404cf5e9f1bca8a1bed9f4a51c0974662a2`, preserved on `rebuild/from-1781`; the owner reported that its ISO booted with a good desktop.

A separate capability correction at `e8350ee80d265addcb94c5d4ae003ac1b626e3a7` passed build workflow #1933, but it is still an isolated candidate branch and has not been reported as manually boot-tested. Do not equate its successful build with a verified boot fix.

The current P0 work remains isolated in draft PR [#115](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/pull/115) on `feat/p0-baseline-reconciliation`; it is not merged. The branch head at this snapshot is `1ffcbf2ddf86afe629b65b800d3bc8862f6f6710`. The branch is 85 commits ahead and 2 commits behind current `main`; inspection of those two mainline commits shows one APIC route test added and then reverted, leaving no net file changes. This is history divergence, not a missing lasting source change; PR #115 remains unmerged and unrebased pending review. Workflows #2079–#2088 completed successfully with all 48 steps each. Runs #2089 and #2090 were triggered by the latest documentation update and were queued at the time of this snapshot. #2077 was the first run containing the boot-initialization-order source-contract test. These runs include host checks, kernel build, BIOS/UEFI ISO creation, checksum, and artifact uploads. No ISO is boot-tested by CI; successful packaging is not manual boot validation.

The default branch includes the framebuffer desktop and native window manager, process-owned windows, native EDITEKX1 executables and EDITEKP1 packages, VFS/EDITEKFS v2 storage, FAT32 package import, Notepad, Task Manager, process/thread/syscall foundations, and host-side tests across memory, paging, CPU discovery, GDT/TSS, interrupt-frame ABI, syscalls, storage, and desktop state. The exact implemented, automated-tested, manually-tested, incomplete, and unsupported status is maintained in [FEATURE_STATUS.md](FEATURE_STATUS.md).

**ISO policy:** GitHub Actions runs host-side tests, builds the freestanding kernel, creates a BIOS/UEFI ISO, and uploads artifacts with a SHA-256 sidecar. CI must not boot or test generated ISO files. ISO testing, installation, and interactive validation are reserved for the owner’s later manual testing.

## Working rules

- Preserve the last known-good bootable commit and keep experimental work on reviewable branches.
- Verify repository code and CI evidence before changing a feature's status.
- Every feature change must include focused host tests where practical, negative/error-path coverage, and an integration test when it crosses a kernel/service boundary.
- A successful build or host-side test proves only the checks actually run; it does not prove full feature usability.
- Keep ISO generation in CI. CI must never boot or test generated ISO files; the owner performs all ISO boot, installation, and interactive testing manually later.
- Do not merge a change solely because it compiles. Require its relevant checks to pass and review the diff for scope and safety.

## Priority 0 — Establish a trustworthy development baseline

### P0.1 Reconcile project status documentation
- [x] Compare README, roadmap, current default-branch commit, open PRs, and latest successful workflows.
- [x] Replace stale build numbers and feature claims with commit-linked evidence.
- [x] Publish a concise feature matrix: implemented, automated-tested, manually-tested, incomplete, and unsupported.
- [x] Reconcile documented limitations with the inspected code and CI configuration; continue updating the matrix as implementation changes.

**Acceptance:** documentation names the exact baseline commit and links to the workflows/artifacts that prove each claimed capability.

### P0.2 Establish a feature-level CI matrix
- [x] Inventory existing workflow jobs and their exact assertions.
- [x] Add targeted Clang static analysis for GDT/TSS, IDT/interrupt, syscall, and scheduler sources to an existing workflow-invoked Makefile test target; the workflow YAML and workflow inventory remain unchanged.
- [ ] Separate compile, host-unit, static-analysis, and ISO-artifact creation results. Do not add CI jobs that boot or test generated ISOs.
- [ ] Make logs and failure diagnostics available as workflow artifacts.
- [ ] Add timeouts and deterministic cleanup for host-side test processes and artifact packaging.
- [x] Ensure a failed required job fails the overall workflow; failed required test steps produced failed workflow runs during P0 regression checks.

**Acceptance:** CI summary makes it clear which capability was tested and which was not; no broad "OS passed" claim is based only on compilation.

### P0.3 Kernel safety and diagnostics audit
- [ ] Complete the exception/IDT/GDT/TSS initialization-order and error-path audit, including owner validation of privileged transition paths.
- [ ] Specifically audit the `int 0x80` syscall entry path: it enables interrupts before dispatch, so nested timer preemption, per-thread TSS `RSP0`, saved register frames, and return-to-user state need an explicit reentrancy/error-path review and focused tests.
- [x] Add source-contract regression checks for syscall assembly register save/restore order, stack alignment, dispatch/return ordering, user-entry selectors, all 32 exception stubs, hardware-error-code vector classification, and common exception-frame cleanup. These tests are run by existing workflow-invoked Makefile targets; they do not execute privileged transitions or prove hardware delivery.
- [x] Add a boot-initialization-order source-contract check for CLI/PIC masking, GDT before IDT, CPU and memory setup, process/thread managers, scheduler self-tests, timer/preemption, user-mode syscall self-test, and fail-stop handling. It is included in the existing interrupt-frame test target; workflow #2077 is the first run with this check.
- [ ] Validate interrupt acknowledgement and spurious-interrupt delivery on supported controllers. Host tests now verify IDT gate registration and GSI-range selection, but cannot prove real controller delivery.
- [x] Add bounds/overflow tests for physical and virtual memory allocation and mapping, including VMM allocation rollback.
- [x] Add host-side GDT/TSS descriptor-layout and stack-policy tests, plus IDT gate registration tests.
- [x] Provision a dedicated aligned TSS IST1 stack for double-fault vector 8 and verify the TSS pointer and IDT IST selector with host tests; actual double-fault delivery remains hardware-unvalidated.
- [x] Extend syscall and interrupt frame tests to assert every saved-register offset and total frame size against the assembly entry layout.
- [x] Add process/thread ID exhaustion and bounded-name tests, plus process/thread stack-allocation and translation-failure cleanup tests.
- [x] Add address-space tests for invalid user-range operations and rollback after each intermediate page-table allocation failure.
- [x] Correct APIC timer/PIT fallback diagnostic line endings; existing workflow #1995 passed all required checks and generated the BIOS/UEFI ISO artifact.
- [x] Existing syscall host tests exercise invalid user pointers and invalid syscall arguments.
- [ ] Add owner-validated unrecoverable exception/fault-path tests beyond serial page-fault address diagnostics.
- [x] Document the current x86-64/long-mode requirement and optional APIC/NX fallbacks; owner validation is still needed to publish a tested compatibility list.

**Acceptance:** focused tests cover success and rejection paths; Host-test output identifies the failure source without relying on ambiguous text parsing.

**P0 assembly/static-analysis follow-up (2026-12-29):** Existing workflow-invoked tests include source-contract checks for `src/syscall_entry.S` and `src/interrupt_stubs.S`, plus Clang static analysis over `src/gdt.c`, `src/interrupts.c`, `src/syscall.c`, and `src/scheduler.c`. A further source-contract check now guards critical `kmain()` initialization ordering and fail-stop branches. Workflows #2073 and #2074 passed the assembly/static-analysis checks; #2077 is the first run containing the boot-order check. Documentation evidence was subsequently refreshed through #2088, including successful completion of #2086–#2088. These are source/static-analysis results only; ring transitions, nested timer preemption, controller EOI behavior, spurious-interrupt delivery, and unrecoverable fault handling still require owner-led hardware validation. No workflow YAML or new workflow was added.

**Syscall/scheduler audit evidence (2026-12-29):** `src/gdt_load.S` executes `LGDT`, reloads CS and the kernel data/stack selectors, then executes `LTR` for selector `0x28`. `kmain()` calls GDT/TSS initialization before IDT initialization. The TSS `RSP0` is populated by the managed scheduler with the selected thread's kernel-stack top before switching into that thread; the user-mode syscall self-test enters ring 3 from such a managed thread. The syscall assembly saves a 160-byte register/privilege-return frame, matching the compile-time offsets in `tests/syscall_frame_test.c`, and enables interrupts before C dispatch. A timer interrupt during dispatch therefore nests on the current thread's kernel stack; the scheduler's saved context and interrupt frame are per-thread. These are source/host-test findings, not proof of actual ring transitions or nested hardware interrupt delivery. Hardware validation remains owner-led.

**Interrupt-controller audit evidence (2026-12-29):** Source review confirms the APIC timer path masks legacy PIC lines and masks LINT0 ExtINT before enabling the periodic Local APIC timer. If APIC timer calibration is unavailable, the PIT fallback remaps the PIC, unmasks only IRQ0, and the IRQ0 handler acknowledges both the PIC and Local APIC ExtINT path. Keyboard and mouse use IOAPIC-routed vectors and issue a Local APIC EOI; the APIC spurious-vector stub returns without EOI. ISA override polarity/trigger flags and MADT GSI bases are applied during routing. Host tests cover IDT vector/gate registration and GSI-range selection, but do not execute MMIO/MSR operations or prove hardware delivery/EOI behavior. No verified source defect was established in this review; controller delivery and fallback behavior remain owner-led hardware checks. The current GDT/TSS and double-fault IST storage is a single static instance; any future SMP/AP startup must provision a separate TSS and IST stack per CPU before starting application processors.

## Priority 1 — Complete the application-facing desktop foundation

### P1.1 Finish the native SDK control set
- [ ] Review and integrate the reusable button and checkbox work only after required checks pass.
- [ ] Add text input/edit control with cursor movement, selection, editing keys, and bounded buffers.
- [ ] Add radio buttons, toggles, sliders, list controls, menus, and dialogs with consistent event semantics.
- [ ] Define keyboard focus, tab order, disabled state, activation/cancellation, and pointer capture rules.
- [ ] Add host-side interaction tests for boundary coordinates, drag-in/drag-out, disabled controls, and focus transitions.

**Acceptance:** controls share documented drawing and input APIs; deterministic host tests cover keyboard and pointer behavior.

### P1.2 Window manager and desktop integration
- [ ] Verify focus, z-order, clipping, redraw invalidation, and overlapping-window hit testing.
- [ ] Implement or complete move, resize, minimize, maximize, restore, and close behavior.
- [ ] Route keyboard input only to the focused window/control.
- [ ] Add keyboard-only navigation for desktop, Start menu, taskbar, and dialogs.
- [ ] Test multiple simultaneous native applications and window cleanup on process exit.

**Acceptance:** host-side state and event tests cover window lifecycle, focus/input routing, and cleanup. The owner performs later interactive ISO validation.

### P1.3 Core desktop applications
- [ ] Complete file manager operations against the real VFS/storage services.
- [ ] Complete Settings with persisted settings and validation.
- [ ] Complete terminal/shell with documented commands and safe argument parsing.
- [ ] Add calculator and system monitor using real OS data.
- [ ] Verify application errors are visible and do not crash the desktop.

**Acceptance:** each shipped app performs real operations and has automated interaction or service-level tests; no display-only mock is represented as functional.

## Priority 2 — Storage, packages, and data integrity

### P2.1 Storage and filesystem hardening
- [ ] Audit block-device bounds, partial I/O, timeout, and error handling.
- [ ] Validate partition parsing against malformed and out-of-range GPT/MBR inputs.
- [ ] Test filesystem allocation, directory traversal, rename/move/delete, and metadata consistency.
- [ ] Test interrupted writes, full-disk behavior, remount, and persistence using host-side mock block devices.
- [ ] Add explicit confirmation and safety checks to destructive disk operations.

**Acceptance:** host-side storage tests cover persistence, corruption, malformed media, and write failures without booting an ISO. The owner performs later manual disk/ISO validation.

### P2.2 Native package lifecycle
- [ ] Document the executable and package formats, ABI, versioning, and compatibility policy.
- [ ] Validate package manifests, path traversal, lengths, checksums, and executable segment permissions.
- [ ] Add package signature/authenticity verification before enabling trusted distribution.
- [ ] Implement dependency/version handling and safe update/rollback behavior.
- [ ] Test install, launch, update, uninstall, interrupted install, and preservation of user data.

**Acceptance:** automated tests cover valid and malicious/malformed packages and verify rollback leaves the system usable.

## Priority 3 — Hardware and networking

### P3.1 Device discovery and driver framework
- [ ] Add PCI enumeration and validated resource discovery.
- [ ] Define driver lifecycle, device ownership, and error reporting.
- [ ] Prioritize the documented virtual-machine devices, then add explicitly selected physical devices.
- [ ] Add USB host/HID support for declared target controllers.
- [ ] Publish a tested hardware compatibility list.

**Acceptance:** each advertised device has a reproducible host-side test or owner-led hardware validation; unsupported devices fail safely and are documented.

### P3.2 Network stack
- [ ] Add a network-device abstraction and a first supported Ethernet driver.
- [ ] Implement and test Ethernet, ARP, IPv4, ICMP, UDP, TCP, DHCP, and DNS in dependency order.
- [ ] Add a socket API and network configuration/diagnostics UI.
- [ ] Validate malformed packets, timeouts, retransmission, and resource exhaustion.
- [ ] Use secure protocols for applications that exchange sensitive data.

**Acceptance:** host-side protocol tests cover address configuration, DNS parsing, data transfer, and error paths. Hardware/network integration is validated separately by the owner.

## Priority 4 — Security, installation, and release readiness

### P4.1 Users and isolation
- [ ] Define user/session and permission models before exposing multi-user claims.
- [ ] Enforce permissions at kernel/service boundaries, not only in UI.
- [ ] Audit syscall pointer/length validation and process address-space isolation.
- [ ] Add adversarial tests for cross-process memory and unauthorized file access.

**Acceptance:** negative tests demonstrate that one process/user cannot access another's protected resources.

### P4.2 Installer, updates, and recovery
- [ ] Build a separate installer/recovery environment.
- [ ] Require explicit target-disk selection and data-loss confirmation.
- [ ] Document owner-led installation and boot-configuration checks on disposable BIOS and UEFI virtual disks; do not run them in CI.
- [ ] Add signed update metadata, integrity checks, rollback, and rescue documentation.
- [ ] Test backup/restore and failed-update recovery.

**Acceptance:** host-side tests cover installer state, migration validation, and rollback. The owner later validates installation/recovery on disposable virtual disks.

### P4.3 Release gate
- [ ] Run the complete automated matrix on a clean commit.
- [ ] Complete documented interactive VirtualBox tests.
- [ ] Publish supported hardware, known limitations, checksums, and reproducible build instructions.
- [ ] Produce one consolidated release ISO only after every unified acceptance requirement is evidenced.

**Acceptance:** every item in the unified acceptance gate in ROADMAP.md has a linked test result or documented manual verification. No unverified capability is advertised.

## Immediate execution order

1. Finish the P0 syscall/interrupt/scheduler error-path audit and add focused regression coverage where behavior can be tested without privileged execution.
2. Complete owner-led validation of ring transitions, TSS `RSP0`, nested timer interrupts, and real interrupt-controller delivery; do not boot-test ISOs in CI.
3. Close the P0 CI evidence gaps within the existing workflow constraints; do not add workflows or edit workflow YAML without authorization.
4. Finish native SDK controls and desktop input/focus behavior.
5. Complete native executable/package lifecycle, storage integrity, isolation, installer/recovery, and the unified release gate.

Update this backlog as pull requests land. Checkboxes should be marked complete only with links to code and passing evidence.
