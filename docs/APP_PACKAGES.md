# EDITEK application packages (EDITEKP1)

EDITEK package files use the .EDP extension. Version 1 is a fixed-layout container for one native EDITEKX1 .EDX executable and a small manifest.

## Package layout

- 64-byte header: magic EDITEKP1, format version, x86-64 architecture, manifest range, executable range, total package size, and FNV-1a 64-bit checksum.
- 136-byte manifest: application ID, display name, version string, executable filename, and manifest capability flags.
- Native EDITEKX1 executable payload.

The manifest fields are bounded, NUL-terminated ASCII strings. Application IDs and filenames reject path separators, dot-directory components, and unsupported characters. Package v1 permits only the defined capability bits; unknown bits are rejected. A zero bitmask grants no optional capabilities. The checksum detects accidental corruption; it is not a cryptographic signature and does not authenticate a publisher.

The executable payload must be a valid native EDITEKX1 v1 image. The package validator checks the package layout and checksum, then delegates segment, address-range, permission, and executable-entry validation to the native executable loader.

## Build and create a package

Build the host-side package builder:

    make edipack

Create a package from a native executable:

    build/edipack --id calculator --name "EDITEK Calculator" --version 1.0.0 --executable build/CALCULATOR.EDX --output build/CALCULATOR.EDP

The executable filename defaults to the uppercased application ID plus .EDX. Use --executable-name NAME.EDX to override it.

## Install from the Files application

When an .EDP package is already present in an EDITEKFS-visible directory, select it in Files and press Enter. Files validates and installs the package under /APPLICATIONS/<app-id>/. The original package file is left in place. To uninstall an installed package, open /APPLICATIONS, select its application folder, press U, then press Enter to confirm or Escape to cancel. The package installer is not yet a graphical package browser. The kernel scans ATA partitions for read-only FAT32 volumes. In Files, press F7 to import .EDP packages from each mounted volume's root and nested directories. The bounded breadth-first scan visits up to 64 directories per volume and lists up to 64 entries per directory. It supports 8.3 aliases and validated printable-ASCII LFNs up to 255 bytes; malformed LFN metadata or unsupported UTF-16 names fall back to the 8.3 alias. The .EDP package extension is matched case-insensitively. After a successful import, Files opens /APPLICATIONS. Press A at any time to open /APPLICATIONS. Select an installed application folder and press U, then Enter to confirm uninstall or Escape to cancel. Uninstall refuses to proceed if the folder contains files beyond the package-owned executable and manifest. FAT32 remains read-only; full Unicode LFN decoding, USB, and hot-plug are not supported.

## Kernel-side package API

The kernel package API provides:

- Validation of EDITEKP1 metadata, checksum, manifest fields, and native executable payload.
- Installation under /APPLICATIONS/<app-id>/ with the executable and PACKAGE.MF manifest.
- Duplicate application-ID rejection.
- Rollback of partially created VFS nodes when installation fails.
- Manifest lookup and uninstall of the package's files.

The installer writes through the VFS binary-safe APIs. The optional FAT32 import API reads a package from a caller-mounted FAT32 directory entry before invoking the same installer. When EDITEKFS storage is mounted, file data is persisted by the filesystem. Without persistent storage, the current RAM-only VFS imposes a small per-file limit and installations are volatile. A graphical package browser, update/rollback flow, publisher signatures, and a complete security model are not yet implemented. The current manifest can grant native-window and private-file read/write capabilities, and private application data is stored separately under `/HOME/<app-id>/`.

## Tests

    make test-app-package
    make test-edipack

GitHub Actions runs these host-side tests and creates/uploads the ISO artifact. CI must not boot or test generated ISO files; the owner performs all ISO testing later.


## Application permissions

Each EDITEKP1 manifest carries a capability bitmask. The package builder accepts `--permissions` with a comma-separated list of `window`, `file-read`, `file-write`, `clipboard-read`, and `clipboard-write`. If omitted, no optional capability is granted. Unknown permission names and unknown manifest bits are rejected.

The kernel copies the validated manifest grants to the new process and checks them at syscall boundaries:
- `window` permits creating, drawing, presenting, closing, and polling native application windows.
- `file-read` permits reading and listing files in the process's private application data.
- `file-write` permits creating, replacing, and deleting files in that private data area.

The Hello sample requests file read/write. The Window Demo requests window access. The Notepad sample requests window, file-read, file-write, clipboard-read, and clipboard-write. These grants are a first least-privilege boundary; user accounts, publisher authentication, and a full permission-management UI remain future work. The Files application protects the installed `PACKAGE.MF` from ordinary edit, rename, and delete operations so its validated capability grants cannot be changed through the text editor. Clipboard reads and writes are separate process capabilities, and the Notepad sample requests both. A graphical permission-confirmation prompt is not implemented yet; install only packages from trusted sources.


The manifest-to-process grant operation is centralized and host-tested: a valid installed manifest copies only its validated capability bits to a new process. If the manifest is missing or invalid, the process remains at the default zero-capability state.


### Bounded user heap

Each loaded native application receives an initially uncommitted heap after its highest ELF load segment and before a guard page protecting the user stack. The current maximum is 64 MiB per process. `editek_brk(NULL)` queries the current break; `editek_brk(new_break)` grows or shrinks it, and `editek_sbrk(bytes)` returns the previous break after successful growth. New pages are user-writable and non-executable. Growth rolls back if any page allocation fails. This is a low-level heap interface; the standard allocation functions are now available through a small freestanding wrapper layer; a complete ISO C library remains future work.


### SDK heap allocator

The SDK provides `editek_malloc`, `editek_free`, `editek_calloc`, and `editek_realloc`. The allocator obtains aligned memory from the process user heap, reuses freed blocks, splits large free blocks, and coalesces adjacent free blocks. Its metadata is process-local; the underlying heap remains bounded by the per-process limit and allocation failure returns `NULL`.


## Task Manager and cooperative application stopping

Open the built-in Task Manager from the Start menu or with Ctrl+Shift+Esc. It lists process IDs, application names, states, heap usage, and private-data roots. Select a process, press E, then press Enter to confirm a cooperative exit request; Escape cancels the confirmation. The desktop process is protected from stop requests. The kernel honors a request at the application's next syscall boundary, closes its windows, and reclaims it after its threads exit. An application that stays in user code without making another syscall can remain in the STOPPING state. This is a cooperative close mechanism, not a forced kill.
