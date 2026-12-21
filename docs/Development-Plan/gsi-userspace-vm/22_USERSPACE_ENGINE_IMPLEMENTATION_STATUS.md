# Userspace Kernel Engine — Initial Implementation Status

## Product classification

The `userspace-engine/` directory is the first native implementation of the
ZeroDroid Userspace Kernel Engine. It is an application-process runtime that
shares the Android host Linux kernel. It is not a Linux kernel image, a GKI
build, a hypervisor, or a complete Android Guest implementation.

AEmulator is a technical reference only. The implementation is ZeroDroid-owned
and uses explicit per-instance ownership and fail-closed dispatch contracts.

## Implemented files

| Path | Implemented contract | State |
|---|---|---|
| `CMakeLists.txt` | Standalone C++17 static library and CTest target | SOURCE-WRITTEN |
| `include/zerodroid/userspace_engine/engine_types.h` | Instance, FD, syscall and error types | SOURCE-WRITTEN |
| `include/zerodroid/userspace_engine/guest_fd_table.h` | Per-instance Guest FD API | SOURCE-WRITTEN |
| `src/guest_fd_table.cpp` | Host FD ownership, duplicate, lookup and cleanup | SOURCE-WRITTEN |
| `include/zerodroid/userspace_engine/runtime_instance.h` | Runtime configuration and lifecycle API | SOURCE-WRITTEN |
| `src/runtime_instance.cpp` | Created/Prepared/Running/Paused/Stopping/Stopped/Failed state transitions | SOURCE-WRITTEN |
| `include/zerodroid/userspace_engine/syscall_dispatcher.h` | Explicit Guest syscall handler registry | SOURCE-WRITTEN |
| `src/syscall_dispatcher.cpp` | Fail-closed dispatch for unregistered syscall numbers | SOURCE-WRITTEN |
| `tests/engine_tests.cpp` | Lifecycle, FD and dispatcher smoke tests | SOURCE-WRITTEN |
| `README.md` | Build and execution-boundary documentation | SOURCE-WRITTEN |

SOURCE-WRITTEN does not mean compiled or tested. No CI build or device run has
been performed as part of this initial source drop.

## Current limitations

This initial foundation does not yet:
- parse or mount Android sparse, ext4 or EROFS GSI images;
- validate and map AArch64 ELF program headers;
- load the Guest Bionic dynamic linker or resolve Android linker namespaces;
- enter Guest ARM64 execution or install a seccomp filter;
- handle SIGSYS or implement the complete ARM64 syscall ABI;
- implement clone, futex, signals, process wait/exit or Guest TLS;
- implement Binder UAPI, Binder transactions or Android service manager;
- implement property service, init, APEX, Zygote or SystemServer;
- provide virtual HALs or a complete Android boot sequence;
- transport Guest graphics buffers/fences to Activity surfaces;
- establish a security boundary equivalent to a kernel VM.

The syscall dispatcher is only an internal registration and invocation contract.
It does not trap Host syscalls. Unregistered Guest syscalls fail closed.

## AEmulator-derived development order

| AEmulator research area | ZeroDroid implementation target |
|---|---|
| GSI/archive handling | `gsi-artifact`, `gsi-container`, `gsi-sparse`, filesystem readers |
| ARM64 runner and entry | `engine-native-arm64` |
| ELF loader and exec | `engine-elf`, `engine-linker` |
| seccomp/SIGSYS | `engine-signal`, `engine-syscall` |
| process/thread lifecycle | `engine-process`, `engine-thread` |
| FD and close_range behavior | `engine-fd` |
| Binder client/daemon | `android-binder-uapi`, `android-binder-protocol`, `android-binder-daemon` |
| GL bridge and buffer transport | `graphics-guest`, `graphics-host`, `graphics-buffer`, `graphics-sync`, `graphics-transport` |
| Android init/property/SELinux | `android-init`, `android-properties`, `android-selinux`, `android-hal-compat` |

The audit reports P09–P14 remain source-level research evidence. They are not
proof that AEmulator is a complete or secure GSI runtime. Each subsystem must
be independently specified, implemented and tested.

## Next implementation gates

1. Add native build verification in CI and compile this foundation on Linux
   and Android NDK toolchains.
2. Add a typed Guest address-space abstraction and bounds-checked memory access.
3. Implement an AArch64 ELF64 parser/validator with overflow and overlap checks.
4. Implement deterministic Guest image file access over read-only GSI readers.
5. Define the ARM64 execution/trampoline ABI and signal-stack contract.
6. Implement a syscall ABI table and audited syscall classification matrix.
7. Only then integrate seccomp/SIGSYS interception behind a capability gate.
8. Build Binder and graphics as independent protocol/runtime subsystems.

## Status vocabulary

- DESIGN: contract documented.
- SOURCE-WRITTEN: source exists in the repository.
- COMPILED: build completed on a named toolchain.
- UNIT-TESTED: tests passed on a named environment.
- DEVICE-TESTED: executed on a named Android device/build.
- QUALIFIED: passed the release acceptance matrix.

Do not promote a file or subsystem to a later state without recorded evidence.
