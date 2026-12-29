#!/usr/bin/env python3
import os
import struct
import subprocess
import sys
import tempfile

TOOL = sys.argv[1]
ELF_HEADER = struct.Struct("<16sHHIQQQIHHHHHH")
PROGRAM_HEADER = struct.Struct("<IIQQQQQQ")
EXE_HEADER = struct.Struct("<8sIIIIQQQQQ")
EXE_SEGMENT = struct.Struct("<QQQQII")
MASK64 = (1 << 64) - 1

def make_elf():
    image = bytearray(4096 + 16)
    ident = bytearray(16)
    ident[:7] = b"\x7fELF\x02\x01\x01"
    ELF_HEADER.pack_into(
        image, 0, bytes(ident), 2, 62, 1, 0x400000,
        ELF_HEADER.size, 0, 0, ELF_HEADER.size,
        PROGRAM_HEADER.size, 1, 0, 0, 0
    )
    PROGRAM_HEADER.pack_into(
        image, ELF_HEADER.size, 1, 5, 4096, 0x400000,
        0x400000, 16, 4096, 4096
    )
    image[4096:] = bytes(range(16))
    return image

def checksum(image):
    value = 14695981039346656037
    for byte in image[64:]:
        value ^= byte
        value = (value * 1099511628211) & MASK64
    return value

with tempfile.TemporaryDirectory() as directory:
    source = os.path.join(directory, "app.ELF")
    output = os.path.join(directory, "app.EDX")
    elf = make_elf()
    with open(source, "wb") as stream:
        stream.write(elf)
    subprocess.run([TOOL, source, output], check=True,
                   capture_output=True, text=True)
    with open(output, "rb") as stream:
        executable = bytearray(stream.read())

    fields = EXE_HEADER.unpack_from(executable)
    magic, version, architecture, header_size, count = fields[:5]
    entry, image_size, table_offset, payload_offset, digest = fields[5:]
    assert magic == b"EDITEKX1"
    assert version == 1 and architecture == 0x8664
    assert header_size == 64 and count == 1
    assert entry == 0x400000 and image_size == len(executable)
    assert table_offset == 64 and payload_offset == 112
    assert digest == checksum(executable)
    segment = EXE_SEGMENT.unpack_from(executable, table_offset)
    vaddr, file_offset, file_size, mem_size, flags, alignment = segment
    assert vaddr == 0x400000 and file_offset == payload_offset
    assert file_size == 16 and mem_size == 4096
    assert flags == 5 and alignment == 4096
    assert executable[file_offset:file_offset + file_size] == bytes(range(16))

    invalid = bytearray(elf)
    struct.pack_into("<H", invalid, 18, 3)
    with open(source, "wb") as stream:
        stream.write(invalid)
    failed = subprocess.run([TOOL, source, output],
                            capture_output=True, text=True)
    assert failed.returncode != 0

    invalid = bytearray(elf)
    struct.pack_into("<I", invalid, ELF_HEADER.size + 4, 7)  # W+X
    with open(source, "wb") as stream:
        stream.write(invalid)
    failed = subprocess.run([TOOL, source, output],
                            capture_output=True, text=True)
    assert failed.returncode != 0

print("EDITEK NATIVE EXECUTABLE PACKER TEST: PASS")
