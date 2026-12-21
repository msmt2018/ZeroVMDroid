# ZeroDroid Userspace Kernel Engine

This directory contains the first standalone native foundation for the ZeroDroid
Userspace Kernel Engine. It is a shared-Host-kernel Guest userspace runtime, not
a Linux kernel, hypervisor, or complete Android implementation.

## Current implementation

- Per-instance runtime lifecycle state machine.
- Per-instance guest-to-host file descriptor ownership table.
- Explicit syscall compatibility handler registry with fail-closed dispatch.
- Standalone CMake build and native tests.

## Build

```sh
cmake -S userspace-engine -B build/userspace-engine -DCMAKE_BUILD_TYPE=Debug
cmake --build build/userspace-engine --parallel
ctest --test-dir build/userspace-engine --output-on-failure
```

## Important execution boundary

This foundation does not yet install seccomp filters, handle SIGSYS, execute
Guest ELF files, emulate the complete ARM64 syscall ABI, provide Binder, mount
GSI filesystems, start Android init, or render Guest Android. Those subsystems
must be implemented and qualified independently. In particular, a registered
syscall handler is an internal dispatch contract; it is not evidence that the
Host kernel has trapped or redirected that syscall.

The engine must never forward an unclassified Guest syscall directly to the
Host kernel. New syscall support is opt-in through audited handlers.
