#!/usr/bin/env python3
import struct
import sys

package_path = sys.argv[1]
expected_id = sys.argv[2].encode() if len(sys.argv) > 2 else b"hello"
expected_name = sys.argv[3].encode() if len(sys.argv) > 3 else b"EDITEK Hello"
expected_executable = sys.argv[4].encode() if len(sys.argv) > 4 else b"HELLO.EDX"
expected_flags = int(sys.argv[5], 0) if len(sys.argv) > 5 else 0
header = struct.Struct("<8sIIIIQQQQQ")
manifest = struct.Struct("<32s48s16s32sII")
elf_header = struct.Struct("<16sHHIQQQIHHHHHH")
program_header = struct.Struct("<IIQQQQQQ")
mask64 = (1 << 64) - 1

with open(package_path, "rb") as stream:
    package = stream.read()

fields = header.unpack_from(package, 0)
magic, version, architecture, header_size, manifest_size = fields[:5]
manifest_offset, executable_offset, executable_size, package_size, digest = fields[5:]
assert magic == b"EDITEKP1" and version == 1
assert architecture == 0x8664
assert header_size == header.size and manifest_size == manifest.size
assert package_size == len(package)
manifest_data = package[manifest_offset:manifest_offset + manifest_size]
executable = package[executable_offset:executable_offset + executable_size]
assert len(executable) == executable_size and executable_size > 0
metadata = manifest.unpack(manifest_data)
assert metadata[0].split(b"\0", 1)[0] == expected_id
assert metadata[1].split(b"\0", 1)[0] == expected_name
assert metadata[2].split(b"\0", 1)[0] == b"1.0.0"
assert metadata[3].split(b"\0", 1)[0] == expected_executable
assert metadata[4] == expected_flags and metadata[5] == 0

value = 14695981039346656037
for byte in manifest_data + executable:
    value ^= byte
    value = (value * 1099511628211) & mask64
assert value == digest

elf = elf_header.unpack_from(executable, 0)
ident, elf_type, machine, elf_version, entry, phoff, shoff, flags, ehsize, phentsize, phnum, shentsize, shnum, shstrndx = elf
assert ident[:7] == b"\x7fELF\x02\x01\x01"
assert elf_type == 2 and machine == 62 and elf_version == 1
assert ehsize == elf_header.size
assert phentsize == program_header.size and phnum > 0
assert phoff + phnum * phentsize <= len(executable)

segments = []
entry_executable = False
for index in range(phnum):
    segment = program_header.unpack_from(executable, phoff + index * phentsize)
    p_type, p_flags, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align = segment
    if p_type != 1:
        assert p_type != 3  # no PT_INTERP dynamic loader
        continue
    assert p_memsz > 0 and p_filesz <= p_memsz
    assert p_offset + p_filesz <= len(executable)
    assert (p_flags & 3) != 3
    if p_flags & 1 and p_vaddr <= entry < p_vaddr + p_memsz:
        entry_executable = True
    segments.append(segment)

assert entry_executable
assert any((segment[1] & 2) and not (segment[1] & 1) for segment in segments)
print(f"EDITEK SDK PACKAGE TEST ({expected_id.decode()}): PASS")
