#!/usr/bin/env python3
"""Source-contract checks for installer-first boot and full empty-disk flow.

These checks complement host-side block-device tests. They do not boot an ISO
or claim physical firmware compatibility.
"""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]


def fail(message):
    raise SystemExit(f"FAIL: {message}")


def require(condition, message):
    if not condition:
        fail(message)


iso_config = (ROOT / "limine.conf").read_text(encoding="utf-8")
installed_config = (ROOT / "limine-installed.conf").read_text(encoding="utf-8")
kernel = (ROOT / "src/kernel.c").read_text(encoding="utf-8")
uefi = (ROOT / "src/uefi_installer.c").read_text(encoding="utf-8")

require(re.search(r"(?m)^default_entry:\s*1\s*$", iso_config) is not None,
        "removable ISO must default to its first Limine entry")
require(iso_config.find("/EDITEK OS Installer") <
        iso_config.find("/EDITEK OS - Live Desktop (Recovery)"),
        "installer must be the first/default ISO entry")
require("cmdline: editek.mode=storage-setup" in iso_config,
        "installer ISO entry must select storage-setup mode")
require("cmdline: editek.mode=live" in iso_config,
        "live desktop must remain a separately selectable recovery entry")
require("cmdline: editek.mode=live" in installed_config and
        "storage-setup" not in installed_config,
        "installed drive must boot normal live desktop mode, not the installer")

redraw_start = kernel.find("static void redraw(")
redraw_end = kernel.find("\nstatic ", redraw_start + 1)
require(redraw_start >= 0 and redraw_end > redraw_start,
        "redraw routine must be present")
redraw = kernel[redraw_start:redraw_end]
installer_guard = redraw.find("if (installer_boot_mode)")
desktop_draw = redraw.find("desktop(fb, app)")
require(installer_guard >= 0 and desktop_draw > installer_guard and
        "draw_app_window(fb, 5);" in redraw[installer_guard:desktop_draw] and
        "return;" in redraw[installer_guard:desktop_draw],
        "installer mode must draw only the full-screen installer and return before desktop rendering")

install_start = kernel.find("static int kernel_install_empty_disk(")
install_end = kernel.find("\nstatic void draw_partition_details", install_start)
require(install_start >= 0 and install_end > install_start,
        "complete empty-disk install routine must be present")
install = kernel[install_start:install_end]
ordered_steps = [
    "editek_install_layout_plan(",
    "editek_install_gpt_write(",
    "editek_install_filesystems_prepare(",
    "vfs_attach_storage(&system_view.device)",
    "editek_package_install_seed(seed, 3u)",
    "editek_uefi_install(&esp_fs, 1, &boot_payload)",
    "blockdev_flush(disk)",
    "editek_package_get_manifest(hello_view.manifest->app_id",
    "return 1;",
]
positions = [install.find(step) for step in ordered_steps]
require(all(position >= 0 for position in positions),
        "install routine is missing a required stage of the full system install")
require(positions == sorted(positions),
        "disk install stages must run in order: GPT, filesystems, root mount, apps, boot files, flush, verification")

remount = install.find("vfs_init();", install.find("blockdev_flush(&system_view.device)"))
verify = install.find("editek_package_get_manifest(hello_view.manifest->app_id")
require(remount >= 0 and verify > remount and
        "vfs_attach_storage(&system_view.device)" in install[remount:verify],
        "installed app manifests must be checked after flushing and remounting the target system partition")
require("gpt_result != 1" in install and "GPT ROLLBACK COULD NOT BE VERIFIED" in install,
        "unverified GPT rollback must stop installation before formatting")

confirm_start = kernel.find("} else if (installer_confirm && key==0x1C) {")
require(confirm_start >= 0 and
        "kernel_install_empty_disk(installer_disk_selected)" in
        kernel[confirm_start:confirm_start + 900],
        "only explicit final confirmation may invoke destructive installation")
require("ALL EXISTING PARTITIONS AND FILES WILL BE DESTROYED" in kernel,
        "final confirmation must disclose full-disk erasure")
require("BOOT THE INSTALLER ISO IN UEFI MODE" in kernel,
        "installer must reject the unsupported legacy BIOS install path")

require("EFI/BOOT/BOOTX64.EFI" in uefi or
        '"BOOTX64.EFI"' in uefi,
        "UEFI installer must write the fallback bootloader")
require("limine.conf" in uefi and "EDITEK-K.ELF" in uefi,
        "UEFI installer must install the boot configuration and kernel")

if "kernel_installed_root_validate()" not in kernel:
    fail("installed root must pass content validation before becoming the active VFS")
for required in (
    '"/DOCUMENTS/WELCOME.TXT"',
    '"/SYSTEM/README.TXT"',
    '"hello", "window-demo", "notepad"',
    "editek_package_get_manifest(required_apps[i], &manifest)",
    '"/APPLICATIONS/"',
    "manifest.executable_name",
    "vfs_find_path(executable_path)",
    "executable->size < sizeof(editek_executable_header_t)",
    "vfs_read_file_data(executable_node, 0u, &header",
    "header.magic[0] != 'E'",
    "editek_executable_validate(image, image_size, &image_info)",
    "header.version != EDI_EXECUTABLE_VERSION",
    "header.architecture != EDI_EXECUTABLE_ARCH_X86_64",
    "header.image_size != executable->size",
    "EDITEK ROOT ERROR: INSTALLED SYSTEM CONTENTS INCOMPLETE",
):
    if required not in kernel:
        fail(f"installed-root validation is missing required content check: {required}")

root_mount = kernel.find("if (editek_root_partition_present)")
require(root_mount >= 0 and
        "partition_is_editek_system_volume" in kernel and
        "vfs_attach_storage(&storage_partitions[i].device)" in kernel[root_mount:],
        "installed boot must mount the GPT-typed EDITEK system root volume")

print("PASS: ISO defaults to full-screen installer, not desktop")
print("PASS: live desktop is a separate recovery boot entry")
print("PASS: installed drive boots normal desktop mode")
print("PASS: empty-disk installation stages are ordered and gated by confirmation")
print("PASS: GPT rollback failure stops before filesystem formatting")
print("PASS: UEFI boot files and typed persistent root volume are installed")
print("NOTE: source-contract checks only; physical hardware testing remains outstanding")
