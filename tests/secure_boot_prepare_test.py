#!/usr/bin/env python3
"""Host regression test for Limine Secure Boot preparation."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts/prepare-secure-boot.py"


def main():
    with tempfile.TemporaryDirectory(prefix="editek-sb-") as temp:
        root = Path(temp)
        limine = root / "limine-mock"
        limine.write_text(
            "#!/usr/bin/env python3\n"
            "import pathlib,sys\n"
            "assert sys.argv[1] == 'enroll-config'\n"
            "p=pathlib.Path(sys.argv[2])\n"
            "assert len(sys.argv[3]) == 128\n"
            "p.write_bytes(p.read_bytes()+sys.argv[3].encode())\n",
            encoding="utf-8")
        limine.chmod(0o755)
        bootloader = root / "BOOTX64.EFI"
        bootloader.write_bytes(b"MZ" + bytes(range(128)))
        kernel = root / "kernel.elf"
        kernel.write_bytes(b"EDITEK-KERNEL-TEST")
        installer = root / "limine.conf"
        installer.write_text(
            "timeout: 10\ndefault_entry: 1\n/Installer\n"
            "    protocol: limine\n"
            "    path: boot():/boot/EDITEK-K.ELF\n"
            "    cmdline: editek.mode=storage-setup\n"
            "/Recovery\n"
            "    protocol: limine\n"
            "    path: boot():/boot/EDITEK-K.ELF\n"
            "    cmdline: editek.mode=live\n",
            encoding="utf-8")
        installed = root / "limine-installed.conf"
        installed.write_text(
            "timeout: 0\ndefault_entry: 1\n/EDITEK OS\n"
            "    protocol: limine\n"
            "    path: boot():/boot/EDITEK-K.ELF\n"
            "    cmdline: editek.mode=live\n",
            encoding="utf-8")
        output = root / "prepared"
        subprocess.run([
            sys.executable, str(SCRIPT),
            "--limine", str(limine),
            "--bootloader", str(bootloader),
            "--kernel", str(kernel),
            "--installer-config", str(installer),
            "--installed-config", str(installed),
            "--output", str(output),
        ], check=True, stdout=subprocess.DEVNULL)
        kernel_hash = hashlib.blake2b(kernel.read_bytes(), digest_size=64).hexdigest()
        for name in ("limine.conf", "limine-installed.conf"):
            text = (output / name).read_text(encoding="utf-8")
            assert f"EDITEK-K.ELF#{kernel_hash}" in text
        installer_efi = output / "EFI/BOOT/BOOTX64.EFI"
        installed_efi = output / "EFI/EDITEK/BOOTX64.EFI"
        assert installer_efi.is_file() and installed_efi.is_file()
        assert installer_efi.read_bytes() != installed_efi.read_bytes()
        manifest = json.loads((output / "EDITEK-SECURE-BOOT.json").read_text())
        assert manifest["signed"] is False
        assert manifest["kernel_blake2b"] == kernel_hash
        assert manifest["installer_config_blake2b"] != manifest["installed_config_blake2b"]
    print("PASS: distinct Limine binaries enroll their matching config hashes")
    print("PASS: kernel path carries the required BLAKE2b-512 integrity hash")
    print("NOTE: mock signing test only; firmware signature trust requires owner keys")


if __name__ == "__main__":
    main()
