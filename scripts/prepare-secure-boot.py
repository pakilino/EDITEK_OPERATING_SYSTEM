#!/usr/bin/env python3
"""Prepare separate Limine EFI binaries with Secure Boot config integrity.

The installer ISO and installed system use different Limine configurations.
Each therefore needs its own EFI binary with that exact config's BLAKE2b-512
checksum enrolled. Optional PE/COFF signing uses owner-provided RSA key/cert;
private keys are never generated or stored by this script.
"""
import argparse
import hashlib
import json
import shutil
import subprocess
from pathlib import Path


def digest(path):
    h = hashlib.blake2b(digest_size=64)
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def hashed_config(source, destination, kernel_hash):
    text = source.read_text(encoding="utf-8")
    target = "path: boot():/boot/EDITEK-K.ELF"
    replacement = target + "#" + kernel_hash
    if text.count(target) != 1:
        raise ValueError(f"{source}: expected exactly one EDITEK kernel path")
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(text.replace(target, replacement), encoding="utf-8")


def run(command):
    subprocess.run(command, check=True)


def prepare(args):
    for path in (args.limine, args.bootloader, args.kernel,
                 args.installer_config, args.installed_config):
        if not path.is_file():
            raise ValueError(f"required input missing: {path}")
    if bool(args.key) != bool(args.cert):
        raise ValueError("--key and --cert must be supplied together")

    out = args.output
    if out.exists():
        shutil.rmtree(out)
    (out / "EFI/BOOT").mkdir(parents=True)
    (out / "EFI/EDITEK").mkdir(parents=True)

    kernel_hash = digest(args.kernel)
    installer_cfg = out / "limine.conf"
    installed_cfg = out / "limine-installed.conf"
    hashed_config(args.installer_config, installer_cfg, kernel_hash)
    hashed_config(args.installed_config, installed_cfg, kernel_hash)

    installer_efi = out / "EFI/BOOT/BOOTX64.EFI"
    installed_efi = out / "EFI/EDITEK/BOOTX64.EFI"
    shutil.copyfile(args.bootloader, installer_efi)
    shutil.copyfile(args.bootloader, installed_efi)

    run([str(args.limine), "enroll-config", str(installer_efi),
         digest(installer_cfg)])
    run([str(args.limine), "enroll-config", str(installed_efi),
         digest(installed_cfg)])

    signed = False
    if args.key and args.cert:
        for target in (installer_efi, installed_efi):
            unsigned = target.with_suffix(".unsigned.efi")
            shutil.move(target, unsigned)
            try:
                run(["sbsign", "--key", str(args.key), "--cert", str(args.cert),
                     "--output", str(target), str(unsigned)])
                run(["sbverify", "--list", str(target)])
            finally:
                unsigned.unlink(missing_ok=True)
        signed = True

    manifest = {
        "format": "EDITEK_LIMINE_SECURE_BOOT_PREPARATION",
        "version": 1,
        "signed": signed,
        "signing_key_owner_provided": signed,
        "kernel_blake2b": kernel_hash,
        "installer_config_blake2b": digest(installer_cfg),
        "installed_config_blake2b": digest(installed_cfg),
        "installer_efi": "EFI/BOOT/BOOTX64.EFI",
        "installed_efi": "EFI/EDITEK/BOOTX64.EFI",
        "note": "Unsigned output is integrity-prepared but cannot boot with firmware Secure Boot enabled."
    }
    (out / "EDITEK-SECURE-BOOT.json").write_text(
        json.dumps(manifest, indent=2) + "\\n", encoding="utf-8")
    print(json.dumps(manifest, indent=2))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--limine", type=Path, required=True)
    parser.add_argument("--bootloader", type=Path, required=True)
    parser.add_argument("--kernel", type=Path, required=True)
    parser.add_argument("--installer-config", type=Path, required=True)
    parser.add_argument("--installed-config", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--key", type=Path)
    parser.add_argument("--cert", type=Path)
    args = parser.parse_args()
    prepare(args)


if __name__ == "__main__":
    main()
