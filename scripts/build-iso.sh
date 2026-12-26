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
    [[ -s "$LIMINE_DIR/$asset" ]] || { echo "Missing Limine asset: $LIMINE_DIR/$asset" >&2; exit 1; }
done

rm -rf "$ISO_ROOT"
mkdir -p "$ISO_ROOT/boot" "$ISO_ROOT/EFI/BOOT"
cp "$KERNEL" "$ISO_ROOT/boot/editek-kernel.elf"
cp limine.conf "$ISO_ROOT/limine.conf"
cp "$LIMINE_DIR/limine-bios.sys" "$ISO_ROOT/limine-bios.sys"
cp "$LIMINE_DIR/limine-bios-cd.bin" "$ISO_ROOT/boot/limine-bios-cd.bin"
cp "$LIMINE_DIR/limine-uefi-cd.bin" "$ISO_ROOT/boot/limine-uefi-cd.bin"
cp "$LIMINE_DIR/BOOTX64.EFI" "$ISO_ROOT/EFI/BOOT/BOOTX64.EFI"

# Build a BIOS + UEFI El Torito ISO. Do not request an appended EFI
# partition here: xorriso 1.5.x fails to resolve Limine's EFI CD image
# as an appended partition on some runners. The UEFI El Torito entry
# remains available for virtual and physical optical-media boot.
xorriso -as mkisofs -R -r -J \
    -b boot/limine-bios-cd.bin \
    -no-emul-boot -boot-load-size 4 -boot-info-table \
    --efi-boot boot/limine-uefi-cd.bin \
    "$ISO_ROOT" -o "$ISO"

"$LIMINE_DIR/limine" bios-install "$ISO"

file "$ISO"
xorriso -indev "$ISO" -report_el_torito as_mkisofs
printf 'Created %s\n' "$ISO"
