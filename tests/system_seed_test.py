#!/usr/bin/env python3
import importlib.util
import json
from pathlib import Path
import struct
import tempfile

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "build-system-seed.py"
spec = importlib.util.spec_from_file_location("system_seed", SCRIPT)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def make_package(path, app_id):
    manifest = bytearray(136)
    manifest[:len(app_id)] = app_id.encode("ascii")
    executable = b"EDX1-test-executable"
    checksum = 14695981039346656037
    for byte in manifest + executable:
        checksum ^= byte
        checksum = (checksum * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    header = module.HEADER.pack(
        b"EDITEKP1", 1, 0x8664, module.HEADER.size, len(manifest),
        module.HEADER.size, module.HEADER.size + len(manifest),
        len(executable), module.HEADER.size + len(manifest) + len(executable),
        checksum,
    )
    path.write_bytes(header + manifest + executable)


with tempfile.TemporaryDirectory() as temporary:
    root = Path(temporary)
    packages = {}
    for app_id, filename, _ in module.APPS:
        packages[app_id] = root / filename
        make_package(packages[app_id], app_id)
    output = root / "seed"
    archive = root / "seed.tar.gz"
    args = type("Args", (), {
        "hello": packages["hello"],
        "window_demo": packages["window-demo"],
        "notepad": packages["notepad"],
        "output": output,
        "archive": archive,
    })()
    module.build(args)
    manifest = module.verify(output)
    assert manifest["root_filesystem_included"] is False
    assert len(manifest["applications"]) == 3
    assert archive.is_file() and archive.stat().st_size > 0

    target = output / "applications" / "HELLO.EDP"
    target.write_bytes(target.read_bytes() + b"tamper")
    try:
        module.verify(output)
    except ValueError as error:
        assert "header" in str(error) or "integrity" in str(error)
    else:
        raise AssertionError("tampered package must fail verification")

print("EDITEK native system seed tests passed")
