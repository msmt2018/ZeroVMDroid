# System Architecture

> Authoritative architecture contract for the official GSI userspace runtime. Updated 2026-12-21.

## Execution model

Guest ARM64 userspace instructions execute natively on the Host ARM64 CPU where ABI and execution conditions permit. Selected Guest syscalls and Android kernel-facing interfaces are captured, translated, emulated, redirected or denied according to explicit policy. This does not instantiate an independent Guest Linux kernel.

## Logical layers

1. Host Android integration: app sandbox, NDK/JNI, file grants, host sockets, EGL/GLES, lifecycle and diagnostics.
2. VM control plane: instance registry, VmInstanceId, state machine, quotas, profile and lifecycle.
3. Guest execution engine: ARM64 entry, ELF loader, Bionic/linker integration, process/thread, memory, signals, futex, FD registry and syscall dispatch.
4. Android compatibility: Binder-compatible daemon/client, properties, ashmem/memfd, logging, init, APEX, SELinux compatibility and HAL/device services.
5. Virtual hardware and bridges: storage, network, display, input, audio and graphics allocation.
6. GSI pipeline: artifact parsing, image readers, metadata, profiles, instance storage and diagnostics.
7. Presentation: Activity/Task, display session, Surface binding and input routing.

These are logical layers, not a claim that every module already exists.

## Guest startup path

Official artifact → safe extraction and validation → image/filesystem inspection → metadata and VINTF analysis → version profile → isolated instance storage → Guest execution environment → Guest /init and RC-driven services → required compatibility/device services → servicemanager/Binder → APEX and version-dependent services → Zygote → SystemServer → SurfaceFlinger → Launcher.

Startup order must be derived from the target image's init RC, APEX RC, properties, service declarations and dependency triggers. Do not hard-code a generic sequence in place of Android init semantics.

## Syscall contract

Classify every syscall as PASS_THROUGH, EMULATE, REDIRECT, TRANSLATE, DENY or UNSUPPORTED. Record ABI, pointer validation, errno, blocking, cancellation, signals, FD effects, concurrency and Host security implications. Seccomp/SIGSYS captures selected calls only; it is not proof that every syscall can be trapped on every Host kernel.

## Process, thread and memory

Maintain per-instance Guest process tables, virtual PID/TID mapping, executable/library roots, environment, properties, FD registry and memory accounting. Underlying tasks remain Host tasks. clone/fork, TLS, signals, futex, robust lists, wait and exit semantics need explicit implementation or documented limitations. Path rewriting is not namespace isolation.

## Binder

Binder compatibility must cover transaction/object/reference/buffer semantics, object relocation, offsets, FD transfer, looper/thread-pool, death notifications and required Binder/HwBinder/VndBinder separation. Unix sockets may be transport, but socket RPC alone is not Binder compatibility. Host and Guest Binder contexts must be isolated.

## Graphics and display

Guest app → Guest graphics stack → buffer queue → SurfaceFlinger → Composer/Gralloc compatibility → per-instance GraphicsSession → buffer transport and fence synchronization → Host renderer → Activity-owned Surface. Define format, stride, usage, ownership, acquire/release fence, damage and teardown. Do not use per-frame Bitmap conversion through Compose state.

Input flows back through Activity events, display transforms, instance-scoped input bridge and Guest input service. Every event carries VmInstanceId and DisplaySessionId.

## Multi-instance lifecycle

Every VM owns independent runtime/process state, writable data, properties, Binder context, virtual devices, GraphicsSession, buffer/fence registries and input route. Activity and Guest Runtime are separate state machines. Surface destruction detaches presentation only; Activity stop does not implicitly stop Guest Runtime. Background survival is best-effort under Android policy.

## Security

Guest UID 0 is virtual only. Host SELinux and app sandbox remain authoritative. Guest access to paths, devices, network and Host APIs is mediated and audited. Import parsers enforce archive, decompression, path, sparse extent and filesystem bounds.

## Separate Guest Kernel architecture

A complete Guest Kernel VM is a separate backend family requiring Guest kernel/DTB/ramdisk, vCPU, Guest RAM, exceptions, interrupts, timer, virtual devices, independent Binder driver/context and backend-specific AVF/KVM/Gunyah/GZVM contracts. It is not created by PRoot, ptrace, LD_PRELOAD or a Binder daemon.

## Detailed documents

See 07–19 for subsystem specifications, 20_MASTER_DESIGN_AND_IMPLEMENTATION_PLAN.md for implementation sequence and 21_SOURCE_FILE_MAP_DETAILED.md for target paths and status rules.
