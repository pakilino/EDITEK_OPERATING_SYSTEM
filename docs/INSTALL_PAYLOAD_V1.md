# EDITEK install payload v1

Phase 1 establishes a reproducible, integrity-checked install payload contract.

## Contents

The v1 payload contains exactly:

- `boot/EDITEK-K.ELF`: the x86-64 EDITEK kernel.
- `EFI/BOOT/BOOTX64.EFI`: the x86-64 UEFI Limine application.
- `limine.conf`: the Limine configuration that points to the installed kernel.
- `EDITEK-PAYLOAD.json`: format/version, architecture, boot protocol, file sizes and SHA-256 digests.

The builder validates the kernel ELF identity, UEFI PE32+ application identity, and required Limine configuration entries. The verifier rejects missing, extra, duplicate, size-mismatched, or digest-mismatched payload entries. The compressed archive uses normalized ownership and timestamps for reproducible output.

## Build

After building the kernel and downloading/building the Limine binary tools:

```sh
python3 scripts/build-install-payload.py build \
  --kernel build/editek-kernel.elf \
  --bootloader limine-binary/BOOTX64.EFI \
  --config limine.conf \
  --output build/install-payload \
  --archive build/editek-install-payload-v1.tar.gz
python3 scripts/build-install-payload.py verify build/install-payload
```

Run the host-side regression test with `make test-install-payload`.

## Important scope boundary

This is a **boot-system payload**, not a complete root filesystem. It does not yet include a persistent system volume, userland files, applications, or a filesystem image. The current kernel starts from the bootloader and does not yet mount a deployed root filesystem. Phase 2 must define and implement the on-disk layout and a safe deployment target before this payload can be installed onto an empty disk. The manifest explicitly records `root_filesystem_included: false` so the artifact cannot be mistaken for a complete OS image.
