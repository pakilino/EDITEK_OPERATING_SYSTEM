#!/usr/bin/env python3
import os
import struct
import subprocess
import sys
import tempfile

TOOL = sys.argv[1]
HEADER = struct.Struct("<8sIIIIQQQQQ")
MANIFEST = struct.Struct("<32s48s16s32sII")
EXE_HEADER = struct.Struct("<8sIIIIQQQQQ")
EXE_SEGMENT = struct.Struct("<QQQQII")
MASK64 = (1 << 64) - 1

def checksum(manifest, executable):
    value = 14695981039346656037
    for byte in manifest + executable:
        value ^= byte
        value = (value * 1099511628211) & MASK64
    return value

def make_executable():
    payload_offset = 112
    image_size = payload_offset + 16
    image = bytearray(image_size)
    EXE_SEGMENT.pack_into(
        image, 64, 0x400000, payload_offset, 16, 4096, 5, 4096
    )
    image[payload_offset:] = bytes(range(16))
    digest = 14695981039346656037
    for byte in image[64:]:
        digest ^= byte
        digest = (digest * 1099511628211) & MASK64
    EXE_HEADER.pack_into(
        image, 0, b"EDITEKX1", 1, 0x8664, 64, 1,
        0x400000, image_size, 64, payload_offset, digest
    )
    return image

with tempfile.TemporaryDirectory() as directory:
    executable_path = os.path.join(directory, "CALCULATOR.EDX")
    package_path = os.path.join(directory, "CALCULATOR.EDP")
    executable = make_executable()
    with open(executable_path, "wb") as stream:
        stream.write(executable)

    command = [
        TOOL, "--id", "calculator",
        "--name", "EDITEK Calculator",
        "--version", "1.0.0",
        "--permissions", "window,file-read,file-write,clipboard-read,clipboard-write",
        "--executable", executable_path,
        "--output", package_path,
    ]
    subprocess.run(command, check=True, capture_output=True, text=True)
    with open(package_path, "rb") as stream:
        package = stream.read()

    fields = HEADER.unpack_from(package, 0)
    magic, version, architecture, header_size, manifest_size = fields[:5]
    manifest_offset, executable_offset, executable_size, total_size, digest = fields[5:]
    assert magic == b"EDITEKP1"
    assert version == 1 and architecture == 0x8664
    assert header_size == HEADER.size
    assert manifest_size == MANIFEST.size
    assert total_size == len(package)
    assert manifest_offset == HEADER.size
    assert executable_offset == HEADER.size + MANIFEST.size
    assert executable_size == len(executable)
    manifest = package[manifest_offset:manifest_offset + manifest_size]
    executable_data = package[executable_offset:]
    values = MANIFEST.unpack(manifest)
    assert values[0].split(b"\0", 1)[0] == b"calculator"
    assert values[1].split(b"\0", 1)[0] == b"EDITEK Calculator"
    assert values[2].split(b"\0", 1)[0] == b"1.0.0"
    assert values[3].split(b"\0", 1)[0] == b"CALCULATOR.EDX"
    assert values[4] == 31 and values[5] == 0
    assert executable_data == executable
    assert digest == checksum(manifest, executable_data)

    invalid_executable = bytearray(executable)
    struct.pack_into("<I", invalid_executable, 12, 3)  # wrong architecture
    with open(executable_path, "wb") as stream:
        stream.write(invalid_executable)
    failed = subprocess.run(command, capture_output=True, text=True)
    assert failed.returncode != 0

    unsafe = command.copy()
    unsafe[unsafe.index("--id") + 1] = "../escape"
    failed = subprocess.run(unsafe, capture_output=True, text=True)
    assert failed.returncode != 0

    invalid_permissions = command.copy()
    invalid_permissions[invalid_permissions.index("--permissions") + 1] = "window,clipboard-copy"
    failed = subprocess.run(invalid_permissions, capture_output=True, text=True)
    assert failed.returncode != 0

print("EDITEK PACKAGE BUILDER TEST: PASS")
