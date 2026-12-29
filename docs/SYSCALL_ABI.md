# EDITEK OS syscall ABI (current subset)

## Entry

User-mode code invokes the kernel with `int 0x80`. The syscall number is passed in `RAX`; arguments are passed in `RDI`, `RSI`, and later registers as defined by each call. The entry stub saves general-purpose registers, dispatches through the kernel, and returns with `iretq`.

The dispatcher verifies that the saved code and stack selectors are ring 3, the instruction pointer is in mapped user executable memory, and the stack pointer is in mapped writable user memory. Pointer-bearing calls validate every user page they read before copying bytes into the kernel.

## Current syscall numbers

| Number | Name | Arguments | Result |
|---:|---|---|---|
| 0 | `GETPID` | none | Current process ID |
| 1 | `WRITE` | `RDI` = user buffer, `RSI` = byte count | Bytes accepted, or -1 on invalid pointer/length |
| 2 | `EXIT` | `RDI` = exit code | Does not return; exits the current thread and marks the process exited when its last live thread exits |
| 3 | `YIELD` | none | 0 after cooperatively yielding to another ready managed thread |

`WRITE` currently accepts 1–128 bytes and sends them to the kernel diagnostic output. It is not yet a general file or terminal write interface. Unknown syscall numbers return -38 (`ENOSYS`).

## Yield behavior

`YIELD` invokes the managed scheduler's cooperative yield path. It allows another ready managed thread to run and returns to the caller when that thread later resumes. A host-side test validates syscall dispatch, pointer checks, and the yield callback. The ring-3 boot self-test also starts a companion managed thread and checks that the companion runs during the user's yield.

This is cooperative behavior: a user program that never makes a syscall or yields can still monopolize execution unless a separate preemptive scheduling path is active.

## Current limitations

- No user-facing application launch service connects VFS executable files to ELF loading and process/thread creation yet.
- The framebuffer desktop loop is not yet a managed scheduler thread, so the new yield syscall is not sufficient by itself to keep the desktop responsive during user applications.
- There is no file open/read/write API, process wait API, signals, shared memory, or dynamic linker.
- The supported executable subset is documented in [EXECUTABLE_FORMAT.md](EXECUTABLE_FORMAT.md).
- Application launch and lifecycle integration is tracked in [issue #63](https://github.com/pakilino/EDITEK_OPERATING_SYSTEM/issues/63).

## CI policy

Host-side syscall dispatch tests and kernel build checks run in GitHub Actions. CI creates and uploads the ISO artifact but must not boot or test generated ISO files; the owner will test them manually later.
