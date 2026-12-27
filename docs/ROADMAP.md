# EDITEK OS — Three-Stage Development Roadmap

EDITEK OS is being developed as an independent x86-64 operating system. The work is organized into three major stages. Each stage may require multiple numbered builds; a stage is complete only after its implementation and acceptance tests pass.

## Current baseline

- Build #81 boots in the project's QEMU smoke test and displays the first graphical desktop in the user's VirtualBox test.
- The current desktop is an early prototype. A visible desktop does not yet mean that window management, persistent storage, hardware support, or general-purpose OS services are complete.
- Do not mark a feature complete merely because the kernel builds or reaches its boot-ready marker.

---

## Stage 1 — Core operating system and interactive desktop

**Goal:** Turn the current graphical prototype into a usable local desktop environment.

### 1. Interactive desktop and input
- [ ] Reliable mouse pointer movement and click handling
- [ ] Keyboard input and basic focus/navigation
- [ ] Functional Start menu and taskbar
- [ ] Desktop shortcuts that launch real applications

### 2. Window manager
- [ ] Create and manage application windows
- [ ] Move, resize, minimize, maximize, and close windows
- [ ] Focus switching and multiple open windows
- [ ] Redraw and input routing without corrupting other windows

### 3. Persistent files and storage
- [ ] Define a stable VFS interface
- [ ] Add block-device abstraction
- [ ] Add disk partition and filesystem support
- [ ] Implement create, read, write, rename, and delete operations
- [ ] Preserve files across reboots

### 4. Application framework and essential apps
- [ ] Define application lifecycle and launch interface
- [ ] Build a functional file manager
- [ ] Build Settings, About, text editor, and calculator
- [ ] Add application error handling and clean shutdown

**Stage 1 acceptance:** A user can operate the desktop with mouse and keyboard, open and switch between applications, manage files on persistent storage, and reboot without losing saved data.

---

## Stage 2 — Hardware, networking, multitasking, and security

**Goal:** Give EDITEK OS the underlying services and device support needed for broader everyday use.

### 5. CPU, memory, and process management
- [ ] GDT, IDT, exception, and interrupt handling
- [ ] Physical and virtual memory managers
- [ ] Kernel heap and memory protection
- [ ] Timer and scheduler
- [ ] Kernel/user privilege separation and system-call interface
- [ ] Process, thread, and inter-process communication model

### 6. Hardware support
- [ ] PCI/PCIe device discovery and ACPI support
- [ ] Storage controllers and device drivers
- [ ] USB host controller and USB HID input
- [ ] Display and graphics driver architecture
- [ ] Audio support
- [ ] Ethernet and Wi-Fi driver strategy

### 7. Networking
- [ ] Network interface abstraction
- [ ] Ethernet link support
- [ ] TCP/IP networking
- [ ] DHCP and DNS
- [ ] Basic network diagnostics and internet access

### 8. Accounts and security
- [ ] User accounts and login flow
- [ ] File and application permissions
- [ ] Process and memory isolation
- [ ] Secure handling of system configuration
- [ ] Security review and vulnerability testing

### 9. Software management
- [ ] Application/package format
- [ ] Install, update, and remove applications
- [ ] Dependency and version handling
- [ ] Trusted package verification

**Stage 2 acceptance:** Multiple isolated applications can run reliably, supported hardware is detected and usable, networking works on supported adapters, and account and permission boundaries are enforced.

---

## Stage 3 — Installation, maintenance, compatibility, and release

**Goal:** Prepare EDITEK OS for installation and dependable use on compatible computers.

### 10. Installer and disk management
- [ ] UEFI bootable installer
- [ ] Disk and partition discovery
- [ ] Guided installation to a selected disk
- [ ] Bootloader and system configuration setup
- [ ] Installation validation and failure recovery

### 11. System maintenance
- [ ] System update mechanism
- [ ] Recovery and rescue environment
- [ ] Diagnostics and system logs
- [ ] Backup and restore strategy
- [ ] Power management and clean shutdown/reboot

### 12. Compatibility and release engineering
- [ ] Define supported hardware baseline
- [ ] Test BIOS/UEFI and VirtualBox boot paths
- [ ] Test storage, input, display, networking, and audio on supported devices
- [ ] Performance, reliability, and security testing
- [ ] Document known limitations and installation instructions
- [ ] Alpha release criteria
- [ ] Stable release criteria

**Stage 3 acceptance:** A user can install EDITEK OS on supported hardware, boot it reliably, update and recover it, and use the documented supported features.

---

## Stage 3 dependency and implementation order\n\nStage 3 work may proceed on non-destructive maintenance and compatibility features, but a disk installer must remain disabled until EDITEK has a tested block-device layer, partition parser, persistent filesystem, and recovery strategy. The installer must never format or overwrite a disk without an explicit confirmation screen and a tested rollback/failure path.\n\nPlanned order: validate diagnostics and logging; add safe shutdown/reboot and recovery boot paths when platform support exists; define supported hardware and repeatable compatibility tests; then implement a guided installer only after persistent storage is ready. Updates and backup/restore likewise depend on persistent storage and a verified package/update format.\n\n## Development and testing rules

1. Implement one focused build at a time; do not combine unrelated kernel changes without a reason.
2. Run the compiler/build workflow and QEMU boot test for every meaningful change.
3. Add feature-specific tests; a successful boot smoke test alone does not prove desktop, storage, networking, or hardware functionality.
4. Only ask the user to install an ISO after its build succeeds and the relevant automated tests pass.
5. Keep incomplete features visibly marked as incomplete. Never treat a mock screen or placeholder as a working subsystem.
6. Mark a task complete only when code and repeatable tests demonstrate the acceptance criteria.

