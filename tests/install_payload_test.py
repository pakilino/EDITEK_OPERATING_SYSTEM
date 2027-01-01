#!/usr/bin/env python3
import importlib.util
import json
from pathlib import Path
import tempfile

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "build-install-payload.py"
spec = importlib.util.spec_from_file_location("install_payload", SCRIPT)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def make_kernel(path):
    data = bytearray(128)
    data[:7] = b"\x7fELF\x02\x01\x01"
    data[18:20] = (62).to_bytes(2, "little")
    path.write_bytes(data)


def make_efi(path):
    data = bytearray(256)
    data[:2] = b"MZ"
    data[0x3c:0x40] = (64).to_bytes(4, "little")
    data[64:68] = b"PE\0\0"
    data[68:70] = (0x8664).to_bytes(2, "little")
    data[84:86] = (70).to_bytes(2, "little")
    data[88:90] = (0x20b).to_bytes(2, "little")
    data[156:158] = (10).to_bytes(2, "little")
    path.write_bytes(data)


with tempfile.TemporaryDirectory() as temporary:
    root = Path(temporary)
    kernel, efi, config = root / "kernel.elf", root / "BOOTX64.EFI", root / "limine.conf"
    make_kernel(kernel)
    make_efi(efi)
    config.write_text(
        "timeout: 10\ndefault_entry: 1\n/EDITEK\n    protocol: limine\n"
        "    path: boot():/boot/EDITEK-K.ELF\n",
        encoding="utf-8",
    )
    output = root / "payload"
    archive = root / "payload.tar.gz"
    args = type("Args", (), {
        "kernel": kernel, "bootloader": efi, "config": config,
        "output": output, "archive": archive,
    })()
    module.build(args)
    manifest = module.verify(output)
    assert manifest["root_filesystem_included"] is False
    assert archive.is_file() and archive.stat().st_size > 0
    assert (output / "boot/EDITEK-K.ELF").is_file()
    assert (output / "EFI/BOOT/BOOTX64.EFI").is_file()

    target = output / "boot/EDITEK-K.ELF"
    target.write_bytes(target.read_bytes() + b"corruption")
    try:
        module.verify(output)
    except ValueError as error:
        assert "integrity" in str(error)
    else:
        raise AssertionError("tampered payload must fail verification")

print("EDITEK install payload tests passed")
