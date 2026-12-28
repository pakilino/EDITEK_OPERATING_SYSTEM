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
exe_header = struct.Struct("<8sIIIIQQQQQ")
exe_segment = struct.Struct("<QQQQII")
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

exe = exe_header.unpack_from(executable, 0)
exe_magic, exe_version, exe_arch, exe_header_size, segment_count = exe[:5]
entry, image_size, table_offset, payload_offset, executable_digest = exe[5:]
assert exe_magic == b"EDITEKX1"
assert exe_version == 1 and exe_arch == 0x8664
assert exe_header_size == exe_header.size
assert image_size == len(executable)
assert 0 < segment_count <= 16
assert table_offset == exe_header.size
assert payload_offset >= table_offset + segment_count * exe_segment.size
assert payload_offset <= len(executable)

value = 14695981039346656037
for byte in executable[exe_header.size:]:
    value ^= byte
    value = (value * 1099511628211) & mask64
assert value == executable_digest

segments = []
entry_executable = False
writable_data = False
for index in range(segment_count):
    segment = exe_segment.unpack_from(
        executable, table_offset + index * exe_segment.size
    )
    vaddr, file_offset, file_size, mem_size, flags, alignment = segment
    assert mem_size > 0 and file_size <= mem_size
    assert file_offset >= payload_offset
    assert file_offset + file_size <= len(executable)
    assert vaddr >= 0x10000 and vaddr % 4096 == 0
    assert alignment == 4096
    assert (flags & 3) != 3
    if flags & 1 and vaddr <= entry < vaddr + mem_size:
        entry_executable = True
    if flags & 2 and not flags & 1:
        writable_data = True
    segments.append(segment)

assert entry_executable
assert writable_data
print(f"EDITEK SDK PACKAGE TEST ({expected_id.decode()}): PASS")
