# ZeroDroid Userspace Kernel Engine

This directory contains the native foundation for the ZeroDroid Userspace Kernel
Engine. It is a shared-Host-kernel Guest userspace runtime, not a Linux kernel,
hypervisor, or complete Android implementation.

## Implemented foundation

- Per-instance runtime lifecycle state machine.
- Per-instance guest-to-host file descriptor ownership table.
- Explicit syscall compatibility handler registry with fail-closed dispatch.
- RAII-backed anonymous Guest memory reservations and bounded memory access.
- ELF64 little-endian AArch64 ET_DYN image validation and PT_LOAD mapping.
- PT_INTERP extraction, load-bias calculation and program-header address discovery.
- ARM64 register/initial-stack ABI data contracts and Host architecture gate.
- Standalone CMake build and native tests.

The ELF loader currently accepts position-independent ET_DYN images. It does
not yet load the interpreter, apply dynamic relocations, build the process
initial stack/auxiliary vector, or transfer control to the ELF entry point.

## Build

    cmake -S userspace-engine -B build/userspace-engine -DCMAKE_BUILD_TYPE=Debug
    cmake --build build/userspace-engine --parallel
    ctest --test-dir build/userspace-engine --output-on-failure

## Important execution boundary

This foundation does not yet install seccomp filters, handle SIGSYS, emulate the
complete ARM64 syscall ABI, provide Binder, mount GSI filesystems, start Android
init, or render Guest Android. A registered syscall handler is an internal
dispatch contract; it is not evidence that the Host kernel has trapped or
redirected that syscall.

The ARM64 ABI contract does not itself execute Guest instructions. Native
execution must remain disabled until the signal/syscall boundary, guest stack,
register transition, fault handling and process cleanup are implemented and
tested together.

The engine must never forward an unclassified Guest syscall directly to the
Host kernel. New syscall support is opt-in through audited handlers.
