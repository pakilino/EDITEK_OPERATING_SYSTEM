# EDITEK OS executable formats (development subset)

## Native EDITEKX1 v1

EDITEKX1 is the native x86-64 executable container used by EDITEK OS. Files use the .EDX extension. The fixed 64-byte header identifies the format version and architecture, records the entry point and image size, and points to up to 16 fixed-size segment descriptors. Each segment specifies a virtual address, file offset/size, memory size, permission flags, and 4096-byte alignment. The checksum covers the segment table and payload.

The host-side edxpack tool converts the supported static ELF64 input into EDITEKX1. ELF is therefore a toolchain input and compatibility fallback; the kernel can validate and load either the native EDITEKX1 image or the legacy ELF64 subset. The Files application recognizes both formats.

The loader rejects malformed ranges, unsupported architecture/version, overlapping virtual segments, invalid entry points, unknown flags, and writable+executable (W+X) segments. Read/write data segments are valid; executable segments are mapped read-only unless the format explicitly grants write permission.

EDITEKX1 v1 does not provide dynamic linking, relocations, shared libraries, PIE/ASLR, or Windows PE/.exe compatibility. The native package installer and application package lifecycle remain separate unfinished work.

## Legacy ELF64 compatibility

## Current support

The legacy ELF compatibility loader accepts a deliberately small static ELF64 executable subset:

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

The current implementation allocates a bounded mapping journal sized from the validated segment page counts plus the four stack pages. If mapping or copying fails, all pages created by that attempt are unmapped.

## Important integration status

ELF validation and loading are kernel facilities, and the repository has a user-mode syscall self-test. The Files application can request launch for recognized static ELF64 or EDITEKX1 files. The loader and process/thread launch path are still a limited development subset; the ring-3 runtime self-test is compiled into the kernel but is not executed by CI. Track that work in [issue #63](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/issues/63).

## CI and ISO policy

Host-side ELF and EDITEKX1 validation/converter tests and the freestanding kernel build run in GitHub Actions. CI may create and upload an ISO artifact, but it must not boot or test generated ISO files. ISO testing is reserved for the owner's later manual testing.


## Current user-mode syscall ABI

User code enters the kernel with `int 0x80`. The syscall number is passed in `RAX`; arguments are passed in `RDI` and `RSI`.

| Number | Name | Arguments | Result |
|---:|---|---|---|
| 0 | `GETPID` | none | Current process ID |
| 1 | `WRITE` | `RDI` = user buffer, `RSI` = byte count | Bytes accepted, or -1 on invalid pointer/length |
| 2 | `EXIT` | `RDI` = exit code | Does not return; exits the current thread and marks the process exited when its last live thread exits |
| 3 | `YIELD` | none | 0 after cooperatively yielding to another ready managed thread |

`WRITE` currently accepts 1–128 bytes and sends them to kernel diagnostic output; it is not yet a general file or terminal API. Unknown syscall numbers return -38 (`ENOSYS`). The dispatcher validates ring-3 selectors, mapped user instruction/stack addresses, and every user page read by pointer-bearing calls.

The cooperative yield path lets another ready managed thread run and returns when the caller resumes. It does not by itself make the framebuffer desktop responsive during user applications: the desktop loop is not yet a managed scheduler thread, and a user program that never yields can monopolize execution unless a separate preemptive scheduling path is active. User-app launch and lifecycle integration remain tracked by [issue #63](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/issues/63).


The loader zero-initializes every mapped user segment page and every user stack page before copying the file-backed segment bytes. This ensures the remaining memory in each segment (including the ELF BSS tail) and the initial user stack do not expose stale physical-page contents. Stack pages are user-writable and non-executable; segment permissions follow the validated ELF program headers.
