# EDITEK OS Secure Boot v1

EDITEK uses Limine's native UEFI Secure Boot policy. This is UEFI-only; legacy
BIOS boot cannot provide UEFI Secure Boot.

## Integrity policy

Limine Secure Boot requires both a firmware-trusted signature on the Limine
EFI executable and an enrolled BLAKE2b-512 checksum of the exact configuration
file. With that checksum enrolled, Limine verifies the configuration and
requires BLAKE2b-512 hashes on all configured kernel/module paths. Hash
mismatches stop boot.

The removable installer and installed OS use different Limine configurations.
They therefore use separate EFI executables:
- `EFI/BOOT/BOOTX64.EFI` is enrolled against `limine.conf`.
- `EFI/EDITEK/BOOTX64.EFI` is enrolled against `limine-installed.conf`.

The installer embeds the installed-system EFI executable as an internal
module and writes that version to the target ESP. The ordinary firmware
fallback path is populated with the installed-system executable only when the
fallback path is unused.

## Build signing

The build uses `scripts/prepare-secure-boot.py` to append the kernel's
BLAKE2b-512 digest to both config kernel paths and run
`limine enroll-config <EFI binary> <config BLAKE2b-512>` for each EFI binary.

A signed Secure Boot ISO is emitted only when repository Actions secrets are
configured:
- `EDITEK_SB_KEY_B64`: base64-encoded PEM RSA private signing key.
- `EDITEK_SB_CERT_B64`: base64-encoded PEM X.509 certificate matching that key.

The workflow signs both enrolled EFI executables with `sbsign`, verifies
their Authenticode signatures with `sbverify`, and publishes the public
certificate as `EDITEK-SecureBoot.cer`. Private key material is deleted from
the runner after signing and is never placed in the repository or artifact.

Without both secrets, CI still validates Limine config enrollment preparation,
but only the normal unsigned ISO is produced. An unsigned prepared EFI binary
is not a Secure Boot bootable image.

## Firmware trust

A signed image is not automatically trusted by every PC. The certificate must
be enrolled in the firmware's Secure Boot allowed-signature database (db), or
the image must be signed by a certificate already trusted by that firmware.
EDITEK's owner must manage the private key securely and perform firmware key
enrollment on test hardware. Do not clear existing platform keys or change
firmware key mode casually; use a test VM or a machine whose firmware keys can
be safely restored.

## Acceptance

CI can validate the enrolled config hashes and PE/COFF signatures. It cannot
prove firmware trust or successful Secure Boot startup. Acceptance requires a
UEFI VM configured to trust the published EDITEK certificate, with Secure
Boot enabled, and successful boot of both the installer ISO and the installed
system. No Secure Boot success is claimed before that test.
