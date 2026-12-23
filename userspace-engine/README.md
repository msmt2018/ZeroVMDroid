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

## Guest Property Service

The Guest property-service path is implemented as layered components:

- `GuestPropertyArea` stores bounded per-VM property values and enforces
  immutable `ro.*` properties after their first assignment.
- `GuestPropertyAreaImage` parses the supported current Bionic property-area
  image layout into an owned immutable snapshot. It is not a live Bionic
  shared-memory ABI implementation.
- `GuestPropertyServiceProtocol` encodes and decodes the fixed-width V1 and
  length-prefixed V2 property-set request formats.
- `GuestPropertyServiceClient` sends writes through an injected,
  VM-scoped socket transport and reads from an injected property snapshot.
- `PosixGuestPropertySocketTransport` connects only to the endpoint supplied
  by `GuestPropertySocketEndpointProvider`; it has no Host property socket
  fallback.
- `GuestPropertyServiceDaemon` dispatches complete requests through an
  injected authorization policy and property writer. The default policy
  denies all writes.
- `PosixGuestPropertyPeerCredentialProvider` obtains PID/UID/GID from
  `SO_PEERCRED`. SELinux peer security context is not yet provided.
- `GuestPropertyServiceConnection` handles one already accepted connection,
  enforces bounded frame sizes and an overall I/O deadline, authenticates the
  peer, dispatches one request, and writes the V2 response.
- `GuestPropertyServiceListener` owns a VM-scoped filesystem AF_UNIX listener,
  bounded pending queue, and fixed worker pool. It closes accepted descriptors
  and removes only the socket inode it created.
- `GuestPropertyContexts` parses bounded AOSP property_contexts declarations,
  resolves exact/longest-prefix labels, validates string/bool/int/uint/double/
  size/enum values, and merges platform/APEX/system_ext/vendor/product/odm
  inputs in init order while rejecting duplicate trie keys.
- `GuestPropertyContextAuthorizationPolicy` applies explicit per-context
  kernel peer UID/GID/security-context allow-lists and denies unmapped properties.
  It is an application-level allow-list, not SELinux enforcement.

The listener does not create mount namespaces, set socket ownership or SELinux
labels, replace Android init, or establish full Bionic interoperability. The
caller must prepare the Guest endpoint path and runtime permissions. Guest UID
0 is not Host root and grants no Host capabilities. The property-context
parser and allow-list adapter do not enforce SELinux; see
`docs/development/GUEST_PROPERTY_CONTEXTS.md`.

Detailed connection contract:
`docs/development/GUEST_PROPERTY_SERVICE_CONNECTION.md`.

Detailed listener lifecycle and security contract:
`docs/development/GUEST_PROPERTY_SERVICE_LISTENER.md`.
