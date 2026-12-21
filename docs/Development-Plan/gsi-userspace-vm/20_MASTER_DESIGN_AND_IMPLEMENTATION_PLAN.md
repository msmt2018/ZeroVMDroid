# ZeroDroid Master Design and Implementation Plan

> Authoritative integrated plan for the official Android GSI userspace runtime.
> Updated: 2026-12-21. All capabilities below are targets until artifact- and device-specific tests pass.

## 1. Product decision

ZeroDroid's primary track is an ARM64 Android userspace runtime for official AOSP and Google GMS GSI artifacts. Guest userspace instructions execute natively on the ARM64 Host CPU where compatible. Selected syscalls and Android kernel-facing interfaces are mediated by the runtime. This track shares the Host Linux kernel and does not boot an independent Guest kernel.

The separate AVF/KVM/Gunyah/GZVM plus Guest Kernel architecture remains a research track. It must not be used to imply that the userspace runtime has independent kernel, virtual interrupt, stage-2 memory or hypervisor isolation.

## 2. Scope

Supported target:
- ARM64 Host Android devices and ARM64 Guest userspace.
- Official AOSP GSI and official Google GMS GSI.
- Raw GSI images, Android sparse images and official GSI ZIP containers.
- ext4 and EROFS when present in the qualified artifact.
- Android 8.0/8.1 legacy profile and Android 9–18 version profiles.
- GMS and non-GMS image classification.

Not supported by the initial product:
- OEM factory/flash/recovery packages, Odin, vendor firmware and bootloader installation.
- Arbitrary custom ROMs and generic Linux rootfs.
- x86/x86_64 Guest ABI.
- Claiming a full Guest Kernel VM, pKVM isolation or unrestricted Host access.
- Assuming every Android release has a currently available official GSI artifact.

## 3. System architecture

### 3.1 Host application and control plane
Responsibilities: import UI, VM registry, stable VmInstanceId, state machine, foreground execution policy, quotas, diagnostics, display Activity and user-authorized bridges.

### 3.2 GSI artifact pipeline
Stages: SELECT → COPY/GRANT → IDENTIFY → EXTRACT → PARSE → VERIFY → ANALYZE → PROFILE → PREPARE → IMPORTED.
Each stage records artifact identity, hash, input/output sizes, elapsed time, warnings, structured error and parser version. Archive paths, symlinks, sparse extents, filesystem metadata and decompression ratios are treated as untrusted.

### 3.3 Guest execution engine
Responsibilities: ARM64 entry, ELF validation/loading, Guest linker/Bionic integration, process/thread lifecycle, memory access, signal handling, futex/synchronization, FD registry and syscall dispatcher.
The engine must maintain per-instance identity and must not confuse Host PID/TID or Host credentials with Guest-visible identities.

### 3.4 Android compatibility runtime
Responsibilities: Binder-compatible transaction service, Binder client shims, property area, shared memory, ashmem/memfd behavior, logging, init RC interpreter/service manager, APEX integration, SELinux compatibility and version-specific HAL surface.
A Binder socket transport is not itself Binder compatibility. Transaction objects, offsets, references, buffers, FD passing, thread-pool and death notification semantics are part of the contract.

### 3.5 Virtual device and host bridges
Responsibilities: virtual block/storage, network, display, input, audio and selected Host APIs. Every bridge is permission-scoped and instance-scoped. Unsupported device services must fail explicitly or be disabled by a qualified profile; never return fake success that misleads Android framework startup.

### 3.6 Graphics and Activity display
Required path: Guest app → Guest graphics stack → buffer queue → SurfaceFlinger → Guest Composer/Gralloc compatibility → GraphicsSession → buffer transport + fence synchronization → Host renderer → Activity Surface.
Input follows the reverse route with display transform and instance-scoped routing. No per-frame Bitmap-to-Compose-state pipeline in production.

### 3.7 Multi-instance
Each instance owns independent process table, runtime state, writable data, property area, Binder context, virtual devices, GraphicsSession, buffer/fence registries and input route. Activity/Surface lifecycle is separate from Guest runtime lifecycle. Surface destruction detaches presentation only.

## 4. Core contracts

### 4.1 Instance identity
All cross-subsystem objects include VmInstanceId. Graphics resources additionally include GraphicsSessionId and generation; buffers/fences have unique per-session handles. No global current VM or global current Surface.

### 4.2 Syscall dispatch
Every syscall is classified PASS_THROUGH, EMULATE, REDIRECT, TRANSLATE, DENY or UNSUPPORTED. For each, document ABI, pointer validation, errno, blocking, cancellation, signals, FD effects and security boundary. Seccomp/SIGSYS captures only selected calls; untrapped syscalls and Host kernel differences are explicit constraints.

### 4.3 FD lifecycle
A unified per-instance FD registry must track Guest FD, Host FD/open-file-description identity, subsystem owner, flags, alias/refcount and cleanup callback. Cover open, close, dup, dup2, dup3, fcntl, close_range, SCM_RIGHTS and exec inheritance. Cleanup must be idempotent and race-safe.

### 4.4 Security
Guest UID 0 is virtual only. No Host root, arbitrary device node, arbitrary path or SELinux bypass. Path mediation must handle dirfd, symlinks, procfs magic links, mount boundaries and TOCTOU. Guest network defaults to outbound policy with no inbound exposure. Import parsing has hard limits and cancellation.

### 4.5 Activity contract
VM runtime is owned by VM manager/service, not Activity. Activity attaches/detaches a presentation surface. Resize updates display configuration. Background survival is best-effort and must not be promised against Android process death, thermal throttling or memory pressure.

## 5. Target module architecture

The logical module groups are:
- app-ui, app-activity, app-vm-manager, vm-control-api, vm-instance, vm-profile, vm-runtime.
- engine-api, engine-native-arm64, engine-elf, engine-linker, engine-process, engine-thread, engine-memory, engine-signal, engine-fd, engine-syscall.
- android-compat-api, android-binder-uapi, android-binder-protocol, android-binder-daemon, android-properties, android-shared-memory, android-logging, android-init, android-apex, android-selinux, android-hal-compat.
- virtual-device-api, virtual-block, virtual-network, virtual-input, virtual-audio, virtual-display.
- graphics-api, graphics-protocol, graphics-session, graphics-buffer, graphics-sync, graphics-transport, graphics-guest, graphics-host, graphics-diagnostics.
- gsi-artifact, gsi-container, gsi-sparse, gsi-ext4, gsi-erofs, gsi-partition, gsi-metadata, gsi-vintf, gsi-profile, gsi-compatibility, gsi-instance-storage.
- platform-android, platform-native, platform-testkit.

These are proposed boundaries, not proof of existing Gradle modules. Inspect the outer build system before creating any module. Keep pure parsers and protocol models independent of Android UI.

## 6. Implementation phases and gates

| Phase | Deliverable | Exit gate |
|---|---|---|
| G0 | Product contract and upstream research | Scope, licenses, source revisions and execution boundary documented |
| G1 | GSI importer | Official ARM64 GSI ZIP/raw image identified, safely extracted and hashed |
| G2 | Image readers | Sparse, ext4 and EROFS metadata/read tests pass on pinned fixtures |
| G3 | Metadata/profile analyzer | API, ABI, build properties, GMS/AOSP, partition and VINTF report reproducible |
| G4 | Native ARM64 engine | Valid ELF and linker smoke tests; malformed ELF rejected safely |
| G5 | Syscall and process runtime | Per-instance process/thread, signal, memory and syscall tests pass |
| G6 | FD and filesystem isolation | FD alias/close/exec tests and path-escape adversarial tests pass |
| G7 | Binder compatibility | Transaction, object, offsets, FD transfer, threading and death tests pass |
| G8 | Android base services | Properties, shared memory, init RC and required services start from image-derived dependencies |
| G9 | Zygote and SystemServer | Version-specific startup evidence and stable service state |
| G10 | Virtual device/HAL contract | Required core HAL/device services satisfy target VINTF and framework expectations |
| G11 | Guest graphics/display | SurfaceFlinger output reaches Activity Surface with buffer/fence correctness |
| G12 | Multi-instance runtime | 2/3/5 instance tests within device limits; closing one instance does not affect others |
| G13 | Android version qualification | Each pinned Android 8–18 artifact receives a pass/fail/unsupported report |
| G14 | Product hardening | Security, performance, lifecycle, recovery and release qualification |

Phase dependencies: G1–G3 can proceed in parallel with G0 research; G4–G6 depend on the execution contract; G7–G10 depend on engine and compatibility interfaces; G11 depends on graphics protocol and Host Surface lifecycle; G12 depends on all instance ownership contracts; G13 is incremental and artifact-pinned.

## 7. First executable milestone

Do not start with the full Launcher or advanced GPU. First prove a deterministic vertical slice:
1. Import and hash one pinned official ARM64 GSI.
2. Parse its filesystem and build properties.
3. Load one known ARM64 Guest ELF with the correct Guest linker.
4. Execute it with isolated paths and a structured syscall trace.
5. Start the minimal required init/compatibility path.
6. Demonstrate a Binder transaction round trip.
7. Persist and reopen instance data.
8. Attach/detach an Activity Surface without stopping the runtime.

Only after these gates pass should the team claim progress toward complete Android framework boot.

## 8. Validation matrix

Every feature has separate statuses: DESIGN, SOURCE_AUDITED, IMPLEMENTED, UNIT_TESTED, DEVICE_TESTED, QUALIFIED. Never collapse them into one “done” flag.

Required test families:
- GSI parser fuzzing, malformed archive, sparse overflow, filesystem bounds, symlink and path traversal.
- ELF malformed headers, segment overlap, integer overflow, linker namespace and relocation tests.
- syscall ABI/errno/cancellation/signal/concurrency tests.
- process/thread/clone/futex/TLS/PID identity tests.
- FD aliasing, close_range, SCM_RIGHTS and race tests.
- Binder transaction, object relocation, buffer ownership and process death tests.
- init trigger/service dependency and version-profile tests.
- VINTF/HAL compatibility tests.
- graphics buffer/fence/lifecycle/context isolation tests.
- Activity recreation, background/foreground, process death and multi-instance tests.

## 9. Performance and reliability targets

Measure import time, startup stage latency, Guest/Host CPU, resident memory, storage I/O, Binder throughput/latency, frame latency, dropped frames, graphics copy volume, audio latency and background resource use. Establish baselines on named devices before setting numeric release thresholds. Never invent universal multi-instance capacity.

## 10. Repository documentation authority

The 00–04 documents define product, scope, architecture, dependency and source-map contracts. This document defines the integrated implementation sequence. Documents 07–19 remain detailed subsystem specifications. Focused AEmulator audit reports record evidence and limitations. Older documents describing a different primary backend must be marked as separate research or revised before implementation.

## 11. Current status

The repository contains planning documents and upstream mirrors. P09–P14 source-level audits have been recorded for selected AEmulator runner, syscall, process/thread, ELF/entry and FD paths. They are not build or device tests. Full audit of the 1,797 unique AEmulator blobs is not complete. The outer application build and production implementation inventory still require verification.
