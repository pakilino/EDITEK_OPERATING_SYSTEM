#!/usr/bin/env python3
"""Build a deterministic, integrity-checked seed payload of native EDITEK apps.

This is not a complete root filesystem. It packages validated .EDP application
packages so a later installer deployment transaction can import them.
"""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import shutil
import struct
import tarfile

APPS = (
    ("hello", "HELLO.EDP", "EDITEK Hello"),
    ("window-demo", "WINDOW_DEMO.EDP", "EDITEK Window Demo"),
    ("notepad", "NOTEPAD.EDP", "EDITEK Notepad"),
)
MANIFEST = "EDITEK-SYSTEM-SEED.json"
HEADER = struct.Struct("<8sIIIIQQQQQ")


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def validate_package(path, expected_id):
    data = path.read_bytes()
    if len(data) < HEADER.size + 136 + 8:
        raise ValueError(f"{path}: package is truncated")
    (magic, version, architecture, header_size, manifest_size,
     manifest_offset, executable_offset, executable_size,
     package_size, checksum) = HEADER.unpack_from(data)
    if (magic != b"EDITEKP1" or version != 1 or architecture != 0x8664 or
            header_size != HEADER.size or manifest_size != 136 or
            manifest_offset != HEADER.size or
            executable_offset != manifest_offset + manifest_size or
            package_size != len(data) or executable_size == 0 or
            executable_offset + executable_size != package_size):
        raise ValueError(f"{path}: invalid EDITEK package header or bounds")
    manifest = data[manifest_offset:executable_offset]
    app_id = manifest[:32].split(b"\\0", 1)[0].decode("ascii", "strict")
    if app_id != expected_id:
        raise ValueError(f"{path}: expected app id {expected_id}, got {app_id}")
    executable = data[executable_offset:]
    value = 14695981039346656037
    for byte in manifest + executable:
        value ^= byte
        value = (value * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    if checksum != value:
        raise ValueError(f"{path}: package checksum mismatch")
    return {"app_id": app_id, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def build(args):
    inputs = (args.hello, args.window_demo, args.notepad)
    out = args.output
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    entries = []
    for (app_id, filename, display_name), source in zip(APPS, inputs):
        if not source.is_file():
            raise ValueError(f"missing application package: {source}")
        details = validate_package(source, app_id)
        destination = out / "applications" / filename
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
        entries.append({
            "path": f"applications/{filename}",
            "display_name": display_name,
            **details,
        })
    manifest = {
        "format": "EDITEK_SYSTEM_SEED",
        "format_version": 1,
        "architecture": "x86_64",
        "payload_kind": "native-application-seed",
        "root_filesystem_included": False,
        "applications": entries,
    }
    (out / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\\n", encoding="utf-8")
    archive = args.archive
    archive.parent.mkdir(parents=True, exist_ok=True)
    with archive.open("wb") as raw:
        with gzip.GzipFile(fileobj=raw, mode="wb", mtime=0) as compressed:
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
    print(f"Built and verified native application seed: {archive}")


def verify(directory):
    manifest = json.loads((directory / MANIFEST).read_text(encoding="utf-8"))
    if (manifest.get("format") != "EDITEK_SYSTEM_SEED" or
            manifest.get("format_version") != 1 or
            manifest.get("root_filesystem_included") is not False):
        raise ValueError("unsupported or misleading system seed manifest")
    entries = manifest.get("applications", [])
    expected = {f"applications/{filename}": app_id for app_id, filename, _ in APPS}
    if len(entries) != len(expected) or {e.get("path") for e in entries} != set(expected):
        raise ValueError("system seed application set is incomplete or duplicated")
    for entry in entries:
        path = directory / entry["path"]
        details = validate_package(path, expected[entry["path"]])
        if details["size"] != entry.get("size") or details["sha256"] != entry.get("sha256"):
            raise ValueError(f"system seed integrity failure: {entry['path']}")
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    build_parser = sub.add_parser("build")
    build_parser.add_argument("--hello", type=Path, required=True)
    build_parser.add_argument("--window-demo", type=Path, required=True)
    build_parser.add_argument("--notepad", type=Path, required=True)
    build_parser.add_argument("--output", type=Path, required=True)
    build_parser.add_argument("--archive", type=Path, required=True)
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
    except (OSError, ValueError, KeyError, UnicodeDecodeError, json.JSONDecodeError) as error:
        raise SystemExit(f"system seed error: {error}")
