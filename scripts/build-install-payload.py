#!/usr/bin/env python3
"""Build and verify a deterministic, installable EDITEK boot-system payload.

The v1 payload is deliberately limited to files the current kernel can boot:
kernel ELF, UEFI Limine loader, and Limine configuration. It is not a root
filesystem image and does not claim to contain a complete userland.
"""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import shutil
import tarfile
import tempfile

PAYLOAD_FILES = (
    ("boot/EDITEK-K.ELF", "kernel"),
    ("EFI/BOOT/BOOTX64.EFI", "uefi_bootloader"),
    ("limine.conf", "boot_config"),
)
MANIFEST = "EDITEK-PAYLOAD.json"


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def validate_inputs(kernel, bootloader, config):
    if not kernel.is_file() or kernel.stat().st_size < 64:
        raise ValueError("kernel input is missing or too small")
    header = kernel.read_bytes()[:20]
    if header[:7] != b"\x7fELF\x02\x01\x01" or int.from_bytes(header[18:20], "little") != 62:
        raise ValueError("kernel must be a little-endian x86-64 ELF64 image")
    if not bootloader.is_file() or bootloader.stat().st_size < 128:
        raise ValueError("UEFI bootloader input is missing or too small")
    with bootloader.open("rb") as stream:
        dos = stream.read(64)
    if dos[:2] != b"MZ":
        raise ValueError("UEFI bootloader must be a PE image")
    pe_offset = int.from_bytes(dos[0x3c:0x40], "little")
    with bootloader.open("rb") as stream:
        stream.seek(pe_offset)
        pe = stream.read(24)
        optional_size = int.from_bytes(pe[20:22], "little") if len(pe) == 24 else 0
        optional = stream.read(optional_size)
    if pe[:4] != b"PE\0\0" or int.from_bytes(pe[4:6], "little") != 0x8664:
        raise ValueError("UEFI bootloader must target x86-64")
    if len(optional) < 70 or int.from_bytes(optional[:2], "little") != 0x20b or int.from_bytes(optional[68:70], "little") != 10:
        raise ValueError("UEFI bootloader must be a PE32+ EFI application")
    text = config.read_text(encoding="utf-8")
    required = ("protocol: limine", "path: boot():/boot/EDITEK-K.ELF")
    if not config.is_file() or any(item not in text for item in required):
        raise ValueError("boot config does not reference the EDITEK Limine kernel")


def build(args):
    validate_inputs(args.kernel, args.bootloader, args.config)
    out = args.output
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    sources = {
        "boot/EDITEK-K.ELF": args.kernel,
        "EFI/BOOT/BOOTX64.EFI": args.bootloader,
        "limine.conf": args.config,
    }
    entries = []
    for relative, source in sources.items():
        destination = out / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
        entries.append({
            "path": relative,
            "size": destination.stat().st_size,
            "sha256": sha256(destination),
        })
    manifest = {
        "format": "EDITEK_INSTALL_PAYLOAD",
        "format_version": 1,
        "architecture": "x86_64",
        "boot_protocol": "limine",
        "payload_kind": "boot-system",
        "root_filesystem_included": False,
        "files": entries,
    }
    (out / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    archive = args.archive or out.with_suffix(".tar.gz")
    archive.parent.mkdir(parents=True, exist_ok=True)
    with archive.open("wb") as raw_archive:
        with gzip.GzipFile(fileobj=raw_archive, mode="wb", mtime=0) as compressed:
            with tarfile.open(fileobj=compressed, mode="w", format=tarfile.PAX_FORMAT) as tar:
                for path in sorted(out.rglob("*")):
                    if path.is_file():
                        info = tar.gettarinfo(str(path), arcname=str(path.relative_to(out)))
                        info.uid = info.gid = 0
                        info.uname = info.gname = ""
                        info.mtime = 0
                        with path.open("rb") as stream:
                            tar.addfile(info, stream)
    verify(out)
    print(f"Built and verified {out} ({archive})")


def verify(directory):
    manifest_path = directory / MANIFEST
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("format") != "EDITEK_INSTALL_PAYLOAD" or manifest.get("format_version") != 1:
        raise ValueError("unsupported payload manifest")
    if manifest.get("architecture") != "x86_64" or manifest.get("boot_protocol") != "limine":
        raise ValueError("unsupported payload architecture or boot protocol")
    expected = {path for path, _ in PAYLOAD_FILES}
    actual = {entry.get("path") for entry in manifest.get("files", [])}
    if actual != expected or len(manifest["files"]) != len(expected):
        raise ValueError("payload manifest file set is incomplete or contains duplicates")
    for entry in manifest["files"]:
        path = directory / entry["path"]
        if not path.is_file() or path.stat().st_size != entry.get("size") or sha256(path) != entry.get("sha256"):
            raise ValueError(f"payload integrity check failed: {entry['path']}")
    if manifest.get("root_filesystem_included") is not False:
        raise ValueError("v1 must not claim to include a root filesystem")
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    build_parser = sub.add_parser("build")
    build_parser.add_argument("--kernel", type=Path, required=True)
    build_parser.add_argument("--bootloader", type=Path, required=True)
    build_parser.add_argument("--config", type=Path, required=True)
    build_parser.add_argument("--output", type=Path, required=True)
    build_parser.add_argument("--archive", type=Path)
    verify_parser = sub.add_parser("verify")
    verify_parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.command == "build":
        build(args)
    else:
        verify(args.directory)
        print(f"Verified {args.directory}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, json.JSONDecodeError) as error:
        raise SystemExit(f"install payload error: {error}")
