# EDITEK native application SDK

The initial SDK exposes the syscall ABI currently implemented by the kernel. It is intentionally small and does not depend on Windows APIs, Linux APIs, or a hosted C library.

## Available calls

Include `<editek/syscall.h>`.

- `editek_getpid()` — return the current process ID.
- `editek_write(buffer, length)` — write up to 128 bytes to the kernel diagnostic output.
- `editek_yield()` — yield the current thread to the scheduler.
- `editek_exit(code)` — request process exit.
- Low-level `editek_syscall0/1/2` helpers expose the current syscall register ABI.

The current SDK does not yet expose file, window, event, graphics, networking, or dynamic-memory APIs. It does not provide a C standard library. The sample is integer-only because the kernel does not yet promise complete user-mode FPU/SSE context management.

## Build the Hello application

Run:

    make sdk-hello

This produces:

- `build/hello.elf` — static x86-64 ELF toolchain output.
- `build/HELLO.EDX` — native EDITEKX1 executable.
- `build/HELLO.EDP` — EDITEKP1 installable package.

The build validates the ELF with edxpack and validates the native executable while packaging it with edipack. GitHub Actions builds and uploads these files as the `editek-native-hello-application` artifact.

## Install and launch

Copy `HELLO.EDP` to the root directory of a FAT32 partition using a supported external method. In EDITEK OS, open Files and press F7 to import packages from mounted FAT32 partitions. Press A to open /APPLICATIONS, open the hello folder, select `HELLO.EDX`, and press Enter to launch it.

The sample writes a short message through the current diagnostic syscall, yields once, and exits. Runtime execution is not performed by CI; the owner performs all ISO testing later.
