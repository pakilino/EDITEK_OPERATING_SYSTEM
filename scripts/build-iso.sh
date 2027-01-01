#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

KERNEL="build/editek-kernel.elf"
LIMINE_DIR="limine-binary"
ISO_ROOT="build/iso_root"
ISO="build/editek-os-x86_64.iso"

[[ -s "$KERNEL" ]] || { echo "Missing kernel: $KERNEL" >&2; exit 1; }
[[ -x "$LIMINE_DIR/limine" ]] || { echo "Limine host utility is missing; build limine-binary first." >&2; exit 1; }

for asset in limine-bios.sys limine-bios-cd.bin limine-uefi-cd.bin BOOTX64.EFI; do
    [[ -s "$LIMINE_DIR/$asset" ]] || { echo "Missing Limine asset: $asset" >&2; exit 1; }
done

rm -rf "$ISO_ROOT"
mkdir -p "$ISO_ROOT/boot" "$ISO_ROOT/EFI/BOOT" "$ISO_ROOT/EFI/EDITEK" "$ISO_ROOT/applications"
[[ -s build/HELLO.EDP && -s build/WINDOW_DEMO.EDP && -s build/NOTEPAD.EDP ]] || {
    echo "Native application seed packages are missing; build SDK packages first." >&2
    exit 1
}
cp build/HELLO.EDP "$ISO_ROOT/applications/HELLO.EDP"
cp build/WINDOW_DEMO.EDP "$ISO_ROOT/applications/WINDOW_DEMO.EDP"
cp build/NOTEPAD.EDP "$ISO_ROOT/applications/NOTEPAD.EDP" 
cp "$KERNEL" "$ISO_ROOT/boot/editek-kernel.elf"
cp "$KERNEL" "$ISO_ROOT/boot/EDITEK-K.ELF"
cp limine.conf "$ISO_ROOT/limine.conf"
cp limine-installed.conf "$ISO_ROOT/limine-installed.conf"
cp "$LIMINE_DIR/limine-bios.sys" "$ISO_ROOT/limine-bios.sys"
cp "$LIMINE_DIR/limine-bios-cd.bin" "$ISO_ROOT/boot/limine-bios-cd.bin"
cp "$LIMINE_DIR/limine-uefi-cd.bin" "$ISO_ROOT/boot/limine-uefi-cd.bin"
cp "$LIMINE_DIR/BOOTX64.EFI" "$ISO_ROOT/EFI/BOOT/BOOTX64.EFI"
cp "$LIMINE_DIR/BOOTX64.EFI" "$ISO_ROOT/EFI/EDITEK/BOOTX64.EFI"

# Optional Secure Boot staging contains distinct Limine binaries, each with
# the checksum of the configuration it will load enrolled in the image.
# The installer and installed OS use different configs, so they cannot share
# one enrolled EFI binary.
if [[ -n "${EDITEK_SECURE_BOOT_PREPARED_DIR:-}" ]]; then
    SECURE_DIR="$EDITEK_SECURE_BOOT_PREPARED_DIR"
    for asset in EFI/BOOT/BOOTX64.EFI EFI/EDITEK/BOOTX64.EFI limine.conf limine-installed.conf; do
        [[ -s "$SECURE_DIR/$asset" ]] || { echo "Missing Secure Boot asset: $SECURE_DIR/$asset" >&2; exit 1; }
        cp "$SECURE_DIR/$asset" "$ISO_ROOT/$asset"
    done
fi

# Create a BIOS + UEFI El Torito optical-disc image. The Limine
# bios-install command modifies hybrid disk images and rejects this
# plain optical ISO because it has no MBR/GPT partition table.
xorriso -as mkisofs -iso-level 2 -V EDITEK_OS_BUILD70 -R -r -J \
    -b boot/limine-bios-cd.bin \
    -no-emul-boot -boot-load-size 4 -boot-info-table \
    --efi-boot boot/limine-uefi-cd.bin \
    "$ISO_ROOT" -o "$ISO"

[[ -s "$ISO" ]] || { echo "ISO was not created." >&2; exit 1; }
file "$ISO"
xorriso -indev "$ISO" -report_el_torito as_mkisofs
printf 'Created optical-media image: %s\n' "$ISO"
