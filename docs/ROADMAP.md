# EDITEK OS — Unified Completion Specification

EDITEK OS is an independent x86-64 operating system intended to provide a usable graphical desktop on a clearly documented set of supported PCs and virtual machines.

This is one integrated product target, not a sequence of user-facing stages. Work may require multiple engineering commits and automated test runs, but experimental intermediate builds are not to be presented as finished releases. The final release is accepted only when the complete acceptance requirements below pass together.

**First-release direction:** EDITEK OS will target a smaller, genuinely usable real-PC MVP before the full long-term feature set is complete. The MVP's required scope and acceptance gates are defined in [MINIMAL_RELEASE.md](MINIMAL_RELEASE.md). This roadmap remains the long-term destination; deferred capabilities here must not block the first release unless they are necessary for the explicitly supported hardware profile or safe operation.

## Boot regression recovery baseline — 2026-12-30

The owner confirms that workflow [#2163](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52694378827), commit `241851da5865150f5c00e94062883b311ea476c8` on `feat/p0-baseline-reconciliation`, is the last ISO that reaches the working desktop. Later workflows on `feat/ahci-controller-discovery` are reported to boot but display a black screen. The AHCI branch diverged from an earlier common ancestor and is 132 commits behind the #2163 baseline; do not treat its successful CI builds as proof of a working desktop.

Recovery work is maintained on `feat/black-screen-recovery-2163`. Recovery work must start from the exact #2163 commit, preserve its working desktop and existing P0 functionality, then reintroduce later changes selectively with focused regression coverage. Do not boot or test generated ISOs in CI; the owner will perform manual ISO testing.

## Current baseline and honest status

The default branch `main` is currently at commit `68383a5d8f2cfe852c610003b6ae87d3d781cea7`. Its latest recorded build is [workflow #1930](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52505671356), which completed successfully. This proves that the workflow's host-side checks, kernel build, and ISO packaging steps passed; it does not prove that this ISO boots or that the OS is generally usable.

The owner's last explicitly confirmed working desktop baseline is [workflow #1931](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52520204366), built from commit `a28b4404cf5e9f1bca8a1bed9f4a51c0974662a2` on `rebuild/from-1781`. The owner reported that this ISO booted to a good desktop. Keep that branch and commit unchanged.

A separate candidate correction is on [`feat/fix-user-syscall-selftest-capability`](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/tree/feat/fix-user-syscall-selftest-capability), commit `e8350ee80d265addcb94c5d4ae003ac1b626e3a7`. Its [workflow #1933](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/actions/runs/52533759020) completed successfully after granting the boot-time user syscall self-test its required window capability. This branch is not part of `main`, and its ISO has not been reported as manually boot-tested. A successful build must not be described as a confirmed boot fix.

See [FEATURE_STATUS.md](FEATURE_STATUS.md) for the current evidence-based feature matrix. Open pull requests on experimental development branches are proposals, not features already included in `main`. EDITEK OS remains an experimental prototype; major work remains in hardware support, networking, scheduling and process isolation, complete security, package lifecycle, installer/recovery, and owner-led validation.

## Unified product requirements

### Boot, kernel, CPU and memory
- Reliable BIOS and UEFI boot on the documented x86-64 target set.
- Correct GDT/TSS/IDT setup, exception handling, interrupt routing, and diagnostic fault reporting.
- Physical and virtual memory management, page tables, kernel heap, allocation/free validation, and memory protection.
- Local APIC/PIC and timer support as appropriate to the target platform.
- Preemptive scheduling, threads, process lifecycle, context switching, synchronization, and inter-process communication.
- User/kernel privilege separation, validated system-call interface, process isolation, and safe fault containment.
- Clean initialization, shutdown, and reboot paths.

### Desktop, input and window management
- Reliable keyboard and pointer support with focus, text entry, shortcuts, and navigation.
- A real window manager: multiple windows, focus switching, move, resize, minimize, maximize, close, z-order, clipping, and correct redraw.
- Functional desktop, Start menu, taskbar, notifications, dialogs, menus, and application launching.
- Input routing to the focused application and accessibility-minded keyboard operation.
- Display modes and framebuffer/graphics abstraction appropriate to supported hardware.

### Persistent storage and file explorer
- A block-device interface with safe read/write/error handling.
- Device discovery for the supported virtual and physical storage controllers.
- Partition-table discovery (GPT and MBR where supported) with bounds validation.
- A documented on-disk filesystem with directory traversal, metadata, allocation, file read/write, rename, copy, move, delete, and persistence across reboot.
- A mount/VFS layer, path handling, permissions, cache/flush behavior, and corruption/error handling.
- A fully working graphical file manager with navigation, selection, create/open/edit/copy/move/rename/delete/search, properties, and meaningful error messages.
- No destructive disk operation without explicit confirmation and safeguards.

### Drivers and hardware
- PCI/PCIe enumeration and ACPI platform discovery.
- Driver framework and device/resource management.
- Keyboard and mouse support for the documented USB and legacy paths; USB host controller and HID support.
- Storage drivers for the declared supported controllers.
- Display/graphics support with a documented fallback.
- Audio architecture and supported audio driver(s).
- Power, battery, thermal, and other device support only where hardware interfaces are available and tested.
- Clearly documented supported devices; never claim universal PC compatibility.

### Networking
- Network-device abstraction and supported Ethernet adapter driver(s).
- Wi-Fi support only for explicitly supported chipsets and firmware with legal redistribution.
- Ethernet framing, ARP, IPv4, ICMP, UDP, TCP, DHCP, DNS, routing, and socket API.
- Network configuration and diagnostics in Settings.
- Verified connectivity tests; secure protocols for applications that communicate over the network.

### Applications and software management
- Stable application ABI/runtime, executable loader, process launch/exit, argument/environment handling, and application lifecycle.
- Working terminal/shell, file manager, text editor, calculator, settings, system monitor, and diagnostics.
- Package format and package manager with install, update, remove, dependency/version handling, signature verification, and rollback behavior.
- Applications must perform real operations through OS services rather than display-only mock interfaces.

### Users, security and reliability
- User accounts, login/session management, password handling using suitable password hashing, and recovery policy.
- File/process permissions and access checks enforced by the kernel/services, not just UI.
- Process and memory isolation, safe syscall validation, and secure defaults.
- Input validation, bounds checking, filesystem consistency checks, and robust error paths.
- Security review and regression tests before release.

### Installer, updates, recovery and system management
- Installer boot environment, disk/partition selection, clear data-loss warnings, explicit confirmation, installation validation, and failure recovery.
- Boot configuration setup for supported BIOS/UEFI systems.
- Safe system updates with integrity/authenticity verification and recovery/rollback strategy.
- Rescue/recovery environment, backup/restore strategy, persistent logs, and diagnostics.
- Clean shutdown/reboot and supported power-management behavior.
- Clear installation, upgrade, recovery, and troubleshooting documentation.

## Unified acceptance gate

Do not call EDITEK OS complete or publish a final release until all of the following are demonstrated on the documented target configuration:

1. BIOS and UEFI boot tests pass where claimed.
2. Desktop input, window management, keyboard focus, and all included applications work in interactive tests.
3. Files can be created, edited, copied, moved, renamed, deleted, and reopened after a full reboot from persistent storage.
4. Multiple user applications run concurrently under the scheduler; process exit and fault isolation work.
5. Memory, exception, timer, and syscall tests pass, including negative/error-path tests.
6. Every advertised device driver is tested against its declared device or emulator.
7. Networking tests demonstrate address configuration, DNS, and real data transfer on supported adapters.
8. User permissions and process isolation are tested, including attempts to access unauthorized resources.
9. Package install/update/remove and failure recovery work.
10. Installer, update, backup/restore, and recovery paths are tested on disposable virtual disks before any physical-device claim.
11. Automated build, static checks, and host-side unit/integration tests pass. CI builds and uploads the ISO artifact only; it must not boot or test generated ISOs. ISO testing is reserved for the owner’s later manual testing.
12. Release notes list the exact supported hardware, known limitations, and verified features.

## Engineering and release policy

- Preserve the owner-confirmed #1781 baseline on `rebuild/from-1781`; do not overwrite or mislabel it as the completed OS.
- Keep implementation changes reviewable and run targeted tests continuously. This is internal engineering discipline, not a user-facing staged release plan.
- Expand host-side automated testing for memory, interrupts, scheduler, filesystem, application services, drivers, networking, permissions, installer, and recovery. Do not boot generated ISO files in CI; the owner will perform ISO testing manually later.
- A workflow passing means only that workflow's checks passed. Never infer desktop, storage, networking, or hardware functionality from a kernel build or boot marker.
- Do not ask the user to install an intermediate build as the final OS. Provide one consolidated release ISO only after the unified acceptance gate passes.
- Never claim support for hardware or features that have not actually been implemented and tested.
