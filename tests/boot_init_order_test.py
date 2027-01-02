#!/usr/bin/env python3
"""Source-contract checks for critical kernel boot initialization ordering.

This verifies source ordering and fail-stop branches only. It does not execute
privileged instructions or prove that hardware initialization succeeds.
"""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "src" / "kernel.c"


def fail(message: str) -> None:
    print(f"FAIL: {message}", file=sys.stderr)
    raise SystemExit(1)


source = SOURCE.read_text(encoding="utf-8")

if '"FAT32 DIRECTORY (READ ONLY)"' in source:
    fail("writable FAT32 File Manager must not be labelled read-only")
if '"FAT32 DIRECTORY"' not in source:
    fail("FAT32 File Manager directory label is missing")

start = source.find("void kmain(void) {")
if start < 0:
    fail("missing kmain entry point")
body = source[start:]
end = body.rfind("\n}")
if end < 0:
    fail("could not locate kmain closing brace")
body = body[:end]

ordered = [
    '__asm__ volatile ("cli"',
    'outb(0x21, 0xFF)',
    'outb(0xA1, 0xFF)',
    "editek_gdt_init()",
    "editek_idt_init()",
    "editek_cpu_detect(&cpu_info)",
    "pmm_init(memory_map, hhdm->offset)",
    "kernel_vmm_init()",
    "kernel_heap_init(&kernel_address_space)",
    "editek_as_manager_init(",
    "editek_thread_manager_init(",
    "scheduler_selftest()",
    "managed_thread_selftest()",
    "editek_timer_init()",
    "preemptive_scheduler_selftest()",
    "managed_preemptive_scheduler_selftest()",
    "user_mode_syscall_selftest()",
    "scheduler_start_preemptive()",
]
positions = []
for token in ordered:
    position = body.find(token)
    if position < 0:
        fail(f"kmain is missing required initialization step: {token}")
    positions.append(position)
if positions != sorted(positions):
    fail("critical boot initialization order changed")

# These operations must stop boot rather than continue with partially
# initialized CPU, memory, process, scheduler, or user-mode state.
for token in (
    "editek_gdt_init()",
    "editek_cpu_detect(&cpu_info)",
    "editek_cpu_enable_nx(&cpu_info)",
    "pmm_init(memory_map, hhdm->offset)",
    "kernel_vmm_init()",
    "kernel_heap_init(&kernel_address_space)",
    "editek_thread_manager_init(&kernel_thread_manager, &kernel_process_manager)",
    "scheduler_selftest()",
    "managed_thread_selftest()",
    "preemptive_scheduler_selftest()",
    "managed_preemptive_scheduler_selftest()",
    "user_mode_syscall_selftest()",
    "scheduler_start_preemptive()",
):
    position = body.find(token)
    closing = body.find("\n    }", position)
    if position < 0 or closing < 0 or "halt_forever();" not in body[position:closing]:
        fail(f"boot failure path does not halt after failed step: {token}")

limine_config = (ROOT / "limine.conf").read_text(encoding="utf-8")
storage_entry = "/EDITEK OS Installer"
live_entry = "/EDITEK OS - Live Desktop (Recovery)"
if storage_entry not in limine_config or live_entry not in limine_config:
    fail("Limine must expose installer-first and live recovery choices")
if "cmdline: editek.mode=live" not in limine_config:
    fail("live desktop entry is missing its explicit boot mode")
if "cmdline: editek.mode=storage-setup" not in limine_config:
    fail("storage setup entry is missing its explicit boot mode")
if "path: boot():/boot/EDITEK-K.ELF" not in limine_config:
    fail("Limine must use the FAT32-compatible installed kernel filename")
iso_builder = (ROOT / "scripts/build-iso.sh").read_text(encoding="utf-8")
if 'cp "$KERNEL" "$ISO_ROOT/boot/EDITEK-K.ELF"' not in iso_builder:
    fail("ISO builder must include the installed-kernel filename for module reuse")
if 'cp "$LIMINE_DIR/BOOTX64.EFI" "$ISO_ROOT/EFI/BOOT/BOOTX64.EFI"' not in iso_builder:
    fail("ISO builder must include the UEFI executable requested by the installer")
if 'cp limine.conf "$ISO_ROOT/limine.conf"' not in iso_builder:
    fail("ISO builder must include the installer Limine configuration")
if 'cp limine-installed.conf "$ISO_ROOT/limine-installed.conf"' not in iso_builder:
    fail("ISO builder must include the installed-system Limine configuration")
installed_config = (ROOT / "limine-installed.conf").read_text(encoding="utf-8")
if "cmdline: editek.mode=live" not in installed_config or "storage-setup" in installed_config:
    fail("installed disk must boot the normal desktop, not reopen the installer")
if limine_config.index(storage_entry) > limine_config.index(live_entry):
    fail("installer must appear before the optional live desktop entry")
if "LIMINE_EXECUTABLE_CMDLINE_REQUEST_ID" not in source:
    fail("kernel must request the Limine executable command line")
if "LIMINE_MODULE_REQUEST_ID" not in source:
    fail("kernel must request Limine modules for the installer")
if "LIMINE_EXECUTABLE_FILE_REQUEST_ID" not in source:
    fail("installer must retrieve the running kernel executable file")
for module_token in (
    '"../EFI/EDITEK/BOOTX64.EFI"',
    '"../limine.conf"',
    '"editek-uefi-installed-bootloader"',
    '"editek-limine-config"',
):
    if module_token not in source:
        fail(f"installer module request is missing: {module_token}")
if ".internal_module_count = 6" not in source:
    fail("Limine must advertise all six installer internal modules")
if '"../limine-installed.conf"' not in source or '"editek-installed-limine-config"' not in source:
    fail("installer must load the installed-system boot configuration separately")
if "kernel_installer_modules_ready()" not in source:
    fail("storage setup must report whether its boot source files were loaded")
if "installer_disk_selected" not in source or "kernel_install_empty_disk(installer_disk_selected)" not in source:
    fail("installer must install to the explicitly selected physical disk")
for install_step in (
    "editek_install_layout_plan(disk->sector_count, &layout)",
    "editek_install_gpt_write(disk, &layout, disk_guid,",
    "if (gpt_result != 1)",
    "GPT ROLLBACK COULD NOT BE VERIFIED",
    "editek_install_filesystems_prepare(&esp_view.device,",
    "vfs_attach_storage(&system_view.device)",
    "editek_package_install_seed(seed, 3u)",
    "editek_uefi_install(&esp_fs, 1, &boot_payload)",
):
    if install_step not in source:
        fail(f"full-disk installer is missing a required stage: {install_step}")
if "CONFIRM ERASE AND INSTALL ON SELECTED DISK" not in source:
    fail("installer must require explicit confirmation before erasing the selected disk")
if "ALL EXISTING PARTITIONS AND FILES WILL BE DESTROYED" not in source:
    fail("installer must clearly disclose the destructive disk operation")
if 'installer_status="INSTALL COMPLETE - RESTART AND SELECT THE EDITEK DRIVE";' not in source:
    fail("successful install must report the installed-drive restart step")
if "SELECT THE PHYSICAL DISK FOR EDITEK OS" not in source:
    fail("installer must show the physical disk selection step")
if "SECURE BOOT STATUS: CHECK UEFI" not in source:
    fail("installer must direct users to the firmware for Secure Boot status")
if "UEFI INSTALL ONLY" not in source:
    fail("installer must disclose UEFI-only installation support")
if "LIMINE_FIRMWARE_TYPE_REQUEST_ID" not in source or "LIMINE_FIRMWARE_TYPE_EFI64" not in source:
    fail("installer must detect and require x86-64 UEFI firmware")
if "BOOT THE INSTALLER ISO IN UEFI MODE" not in source:
    fail("installer must explain when the ISO was booted in legacy BIOS mode")
if "installer_boot_mode = kernel_storage_setup_requested();" not in source:
    fail("installer boot mode must be separated from normal desktop boot")
if "if (installer_boot_mode)" not in source or "draw_app_window(fb, 5);" not in source:
    fail("installer boot must render its own full-screen UI instead of the desktop")
if "default_entry: 1" not in limine_config or "timeout: 10" not in limine_config:
    fail("Limine must default to the installer and allow time for boot selection")
if "installer_boot_mode = kernel_storage_setup_requested();" not in source or "if (installer_boot_mode)" not in source or "open_app_window(fb,5)" not in source:
    fail("storage setup boot mode must automatically open the installer-only interface")
if "} else if(app==2) {" not in source or "DISPLAY MODE IS SET BY THE BOOT FIRMWARE" not in source:
    fail("Settings must describe the real display mode without offering fake controls")
for setting in (
    "fb->width",
    "fb->height",
    "keyboard_irq_active",
    "diagnostics_mouse_available",
):
    if setting not in source:
        fail(f"Settings panel is missing actual device state: {setting}")
if "} else if(app==4) {" not in source:
    fail("Diagnostics application must render a real diagnostics panel")
for diagnostic in (
    "diagnostics_cpu.vendor",
    "diagnostics_cpu.family",
    "diagnostics_cpu.has_nx",
    "diagnostics_storage_device_count",
    "storage_partition_count",
    "fat32_volume_count",
    "diagnostics_controllers.ahci_found",
    "diagnostics_controllers.nvme_found",
    "disk_vfs_ready",
):
    if diagnostic not in source:
        fail(f"Diagnostics panel is missing live status: {diagnostic}")
if "ACPI S5 TABLE / PM1" not in source or "acpi_power_info.has_s5" not in source:
    fail("Diagnostics panel must report whether ACPI S5 metadata is available")
if "FIRMWARE POWER-OFF IS NOT GUARANTEED" not in source:
    fail("Diagnostics must not promise firmware power-off from ACPI table discovery alone")

# AHCI command submission must be able to ring PxCI through the real
# kernel MMIO accessor. A mock-only test cannot catch an accessor range bug.
port_writer_start = source.find("static int storage_ahci_port_write32(")
port_writer_end = source.find("static void storage_ahci_relax(", port_writer_start)
if port_writer_start < 0 or port_writer_end < 0:
    fail("kernel is missing the AHCI port MMIO write accessor")
port_writer = source[port_writer_start:port_writer_end]
if "offset > EDI_AHCI_PORT_REG_CI" not in port_writer:
    fail("AHCI port MMIO writer must permit the PxCI command-issue doorbell")
if "offset > EDI_AHCI_PORT_REG_SERR" in port_writer:
    fail("AHCI port MMIO writer must not reject PxCI above PxSERR")

# AHCI DMA startup must establish controller-wide ownership before
# allocating or programming OS DMA memory. Quiesce every implemented port,
# clear/read back PCI bus mastering, then allocate/program, then enable it.
ahci_start = source.find("/* First stop every implemented port")
if ahci_start < 0:
    fail("AHCI startup must quiesce implemented ports before DMA setup")
ahci_setup = source[ahci_start:ahci_start + 6000]
ahci_order = [
    "editek_ahci_port_quiesce(",
    "editek_pci_disable_bus_master(",
    "editek_ahci_port_dma_prepare(",
    "editek_ahci_port_dma_program(",
    "editek_pci_enable_bus_master(",
]
ahci_positions = []
for token in ahci_order:
    position = ahci_setup.find(token)
    if position < 0:
        fail(f"AHCI startup is missing required ownership step: {token}")
    ahci_positions.append(position)
if ahci_positions != sorted(ahci_positions):
    fail("AHCI startup must quiesce, disable bus mastering, allocate/program DMA, then enable bus mastering")
if ("A failed enable/read-back does not prove" not in source or
    "if (!editek_pci_disable_bus_master(" not in source or
    "retain_dma_resources = 1;" not in source):
    fail("AHCI startup must verify bus mastering is disabled before releasing DMA buffers after an enable failure")


# Installed systems must mount the GPT-typed EDITEK system volume first.
# A random EDITEKFS data partition must not shadow the installed root volume.
if "partition_is_editek_system_volume" not in source:
    fail("kernel must recognize the project-reserved EDITEK system-volume GPT type")
if "storage_partition_is_system_volume" not in source:
    fail("kernel must retain EDITEK system-volume identity during disk discovery")
if "storage_partition_is_system_volume[partition_index]" not in source:
    fail("kernel must record the system-volume partition identity")
if "int editek_root_partition_present = 0;" not in source:
    fail("kernel must distinguish an absent root partition from a failed root mount")
root_mount = source.find("if (editek_root_partition_present)")
legacy_mount = source.find("EDITEK VFS: LEGACY DISK FILESYSTEM MOUNTED")
if root_mount < 0 or legacy_mount < root_mount:
    fail("typed EDITEK root volume must be considered before legacy data volumes")
if "EDITEK ROOT ERROR: SYSTEM VOLUME FOUND BUT MOUNT FAILED" not in source:
    fail("kernel must report a failed typed root mount instead of silently switching disks")
if "if (!disk_vfs_ready && vfs_attach_storage(&view->device))" in source:
    fail("kernel must not mount the first discovered EDITEKFS volume during disk enumeration")
partition_source = (ROOT / "src" / "partition.c").read_text(encoding="utf-8")
if "int partition_is_editek_system_volume(" not in partition_source:
    fail("partition layer must expose EDITEK system-volume GPT identification")
partition_test = (ROOT / "tests" / "partition_test.c").read_text(encoding="utf-8")
if "test_editek_system_volume_identification" not in partition_test:
    fail("partition tests must cover EDITEK system-volume GUID recognition")

# Real arrow keys are E0-prefixed; installer selection must receive the
# normalized Up/Down scan codes even though generic extended-key routing drops
# those events from the legacy single-byte key path.
for token in (
    "if (active_app == 5 && extended && !released",
    "(base_code == 0x48u || base_code == 0x50u)",
    "key = (int)base_code;",
):
    if token not in source:
        fail(f"installer does not preserve extended arrow navigation: {token}")

# Installer partition review must expose real GPT New/Delete operations,
# require confirmation, and keep Format visibly unavailable until implemented.
for token in (
    'STEP 2 - WHERE DO YOU WANT TO INSTALL EDITEK OS?',
    'files_disk_partition_count(installer_disk_selected)',
    'files_disk_partition_at(installer_disk_selected,ordinal)',
    'if (key==0x48 && installer_selected>0)',
    'if (key==0x50 && installer_selected>=0',
    'editek_gpt_find_free_extent(',
    'editek_gpt_create_partition(',
    'editek_gpt_delete_partition(',
    'installer_partition_action == 1',
    'installer_partition_action == 2',
    'ENTER CREATE  BACKSPACE CANCEL',
    'ENTER DELETE  BACKSPACE CANCEL',
    'F FORMAT NOT AVAILABLE YET',
    'installer_refresh_disk_partitions(',
    'CANNOT EDIT THE CURRENT SYSTEM DISK',
    'installer_disk_stage=2;',
    'WARNING: CURRENT INSTALL STILL REPARTITIONS THE ENTIRE DISK',
):
    if token not in source:
        fail(f"installer partition editor is missing required behavior/disclosure: {token}")

print("PASS: Limine exposes explicit live and storage setup startup choices")
print("PASS: kernel requests and parses the selected boot mode")
print("PASS: critical GDT/IDT, CPU, memory, scheduler, timer, and user-mode boot ordering")
print("PASS: critical initialization and self-test failures retain fail-stop handling")
print("NOTE: source contract only; real hardware behavior remains owner-validated")

if '#include "power.h"' not in source:
    fail("kernel must use the tested storage-safe power transition helper")
if "editek_power_flush_devices(storage_devices, storage_count)" not in source:
    fail("shutdown/restart must flush every writable physical disk before transition")
if 'base_code == 0x42u' not in source or 'base_code == 0x43u' not in source:
    fail("F8 shutdown and F9 restart shortcuts must be present")
if "CONFIRM SHUTDOWN?" not in source or "CONFIRM RESTART?" not in source:
    fail("power actions must require visible confirmation")
if "SAVE OPEN FILES BEFORE CONTINUING" not in source:
    fail("power confirmation must warn about unsaved application data")
if "DISK FLUSH FAILED - ACTION BLOCKED" not in source:
    fail("power transition must be blocked when a writable disk cannot flush")
if "ACPI POWER-OFF UNAVAILABLE - USE POWER BUTTON" not in source:
    fail("unsupported ACPI shutdown must accurately require manual power-off")
if "ACPI POWER-OFF REQUESTED - USE POWER BUTTON IF STILL ON" not in source:
    fail("ACPI shutdown must explain the fallback if firmware does not power off")
if "edi_acpi_request_soft_off(&acpi_power_info, &acpi_io" not in source:
    fail("shutdown must use the validated ACPI S5 request helper")
if "outb(0x64, 0xFE)" not in source:
    fail("restart must issue the supported 8042 reset request")
power_source = (ROOT / "src/power.c").read_text(encoding="utf-8")
if "if (!device->write) continue;" not in power_source:
    fail("read-only devices must not block a power transition")
if "!device->flush || !blockdev_flush(device)" not in power_source:
    fail("writable devices without a successful flush must block power transitions")
power_test = (ROOT / "tests/power_test.c").read_text(encoding="utf-8")
for case in ("NULL, 0", "NULL, 1", "flush_result = 1", "flush_result = 0"):
    if case not in power_test:
        fail(f"power flush regression coverage is missing: {case}")

# Legacy ATA PIO must wait for the selected device to become idle before
# writing its task file, and after the LBA28 device/head update.
ata_source = (ROOT / "src" / "ata_pio.c").read_text(encoding="utf-8")
identify_start = ata_source.find("static int identify(")
identify_end = ata_source.find("static int ata_read(", identify_start)
if identify_start < 0 or identify_end < 0:
    fail("ATA PIO IDENTIFY routine is missing")
identify_body = ata_source[identify_start:identify_end]
identify_command = identify_body.find("ATA_CMD_IDENTIFY")
if (identify_body.find("if (!wait_idle(d->io)) return 0;") < 0 or
        identify_body.find("if (!wait_idle(d->io)) return 0;") > identify_command or
        identify_body.rfind("if (!wait_idle(d->io)) return 0;") <
        identify_body.find("identify_data[i] = inw")):
    fail("ATA IDENTIFY must wait for idle before issue and after its data phase")

for function_name, next_name, command in (
    ("static int ata_read(", "static int ata_write(", "ATA_CMD_READ_PIO);"),
    ("static int ata_write(", "#ifdef EDITEK_QEMU_STORAGE_TEST", "ATA_CMD_WRITE_PIO);"),
):
    start = ata_source.find(function_name)
    end = ata_source.find(next_name, start)
    if start < 0 or end < 0:
        fail(f"ATA PIO routine is missing: {function_name}")
    body = ata_source[start:end]
    select = body.find("select_device(d, d->lba48);")
    after_select = body.find("if (!wait_idle(d->io)) return 0;", select)
    issue = body.find(command, select)
    if select < 0 or after_select < 0 or issue < 0 or after_select > issue:
        fail(f"{function_name} must wait for the selected ATA device before issuing I/O")
    head = body.find("ATA_REG_HDDEVSEL", select)
    if head >= 0:
        delay = body.find("io_delay(d->control);", head)
        ready = body.find("if (!wait_idle(d->io)) return 0;", delay)
        if delay < 0 or ready < 0 or ready > issue:
            fail(f"{function_name} LBA28 head update must settle before command issue")

