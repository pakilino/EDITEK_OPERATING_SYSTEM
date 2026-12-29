# EDITEK OS executable format (development subset)

## Current support

The current loader accepts a deliberately small static ELF64 executable subset:

- ELF class: 64-bit.
- Byte order: little-endian.
- Machine: x86-64.
- ELF type: `ET_EXEC` (fixed-address executable).
- ELF version: 1.
- Program headers: between 1 and 64 entries, using the ELF64 program-header size.
- Loadable segments: at least one and no more than `EDI_ELF_MAX_LOAD_SEGMENTS` (16).
- Input image size: no more than 64 MiB.
- Loadable segment virtual addresses: at or above `0x10000`, below the user-address ceiling `0x0000800000000000`.
- Segment file offsets and virtual addresses must be page-aligned; `p_align` must be zero or 4096.
- Segment file size must not exceed its memory size.
- Segment flags are limited to read/write/execute, and writable + executable segments are rejected.
- Page-rounded load segments must not overlap.
- The entry point must lie inside an executable load segment.

The loader rejects dynamic-linker requirements (`PT_INTERP`), dynamic sections (`PT_DYNAMIC`), and TLS program headers (`PT_TLS`). It does not implement relocations, shared libraries, PIE/ASLR, or a dynamic linker. Other non-load program headers are not used by the loader.

## Loading behavior

`editek_elf_load()` requires an already-created process address space. It maps owned user pages for each loadable segment, copies the file-backed bytes, relies on zeroed pages for the zero-filled tail, and maps a four-page writable, non-executable user stack at the supplied stack top. If mapping or copying fails, pages mapped during that load attempt are unmapped.

The current implementation uses a bounded mapping journal sized for up to 256 image pages plus the four stack pages. Images exceeding that page budget fail rather than being partially retained.

## Important integration status

ELF validation and loading are kernel facilities, and the repository has a user-mode syscall self-test. The graphical file manager does **not** yet launch arbitrary ELF files. A complete launch service still needs to connect VFS file selection, ELF loading, process/thread creation, user-mode entry, scheduler responsiveness, syscall handling, and safe process/thread reaping. Track that work in [issue #63](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/issues/63).

## CI and ISO policy

Host-side ELF validation tests and the freestanding kernel build run in GitHub Actions. CI may create and upload an ISO artifact, but it must not boot or test generated ISO files. ISO testing is reserved for the owner's later manual testing.
