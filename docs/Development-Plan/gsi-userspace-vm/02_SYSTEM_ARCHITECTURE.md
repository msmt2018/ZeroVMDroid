# System Architecture

## Architecture contract

ZeroDroid uses a userspace execution backend. Guest ARM64 instructions execute natively on the host ARM64 CPU where the execution model permits; selected Guest syscalls and Android kernel-facing interfaces are captured, translated, emulated, redirected or denied. This does not instantiate an independent Guest Linux kernel.

## Six logical layers

1. **Host Android Runtime** — App sandbox, NDK, JNI, native threads, file grants, host sockets, EGL/Vulkan, lifecycle and diagnostics.
2. **Virtual Hardware** — block/storage, display, input, audio, network, graphics allocation and device adapters.
3. **Guest Execution Engine** — ARM64 entry/runtime, ELF loader, linker, process/thread, memory, signal, FD, futex and syscall dispatch.
4. **Android Compatibility** — Binder, properties, ashmem/memfd, logging, init, APEX, SELinux compatibility and HAL services.
5. **GSI Import and Boot Management** — artifact parsing, image readers, metadata, version profiles, instance storage and boot diagnostics.
6. **Host UI and Instance Management** — import UX, VM lifecycle, multiple Activities, display sessions, input and settings.

These are logical layers, not a claim that every layer exists in the repository.

## Guest boot path

Official artifact → safe extraction and validation → image/filesystem inspection → GSI profile → isolated instance storage → Guest execution environment → init → required compatibility/device services → servicemanager/Binder → apexd and version-dependent services → Zygote → SystemServer → SurfaceFlinger → Launcher.

Actual init ordering comes from the target image's RC files, APEX RC files, properties and service dependencies. A planner must not replace Android init with a fixed hand-written service order.

## Syscall policy

Classify each syscall as PASS_THROUGH, EMULATE, REDIRECT, TRANSLATE, DENY or UNSUPPORTED. Record ABI, argument layout, result, errno, blocking, cancellation, signal and concurrency semantics. Do not assume seccomp/SIGSYS can intercept every syscall on every host.

## Guest display and input data path

Guest applications render through the Guest Android graphics stack. The intended output path is:

Guest app → Guest UI/Skia/graphics API → Guest buffer allocation and queue → SurfaceFlinger → Guest Composer/Gralloc integration → per-instance graphics bridge → buffer transport plus fence synchronization → Host renderer → Activity-owned Android Surface.

The Guest must not call Host Activity drawing APIs directly. Buffer identity, format, dimensions, usage, ownership, synchronization and release are explicit protocol fields. The host may share one physical GPU among sessions; it does not promise one physical context/device per Guest. Avoid frame-by-frame Bitmap conversion through Kotlin/Compose state.

Input travels in the reverse direction: Activity MotionEvent/KeyEvent/pointer input → coordinate and display transform → instance-scoped input bridge → virtual input device → Guest InputReader/InputDispatcher. Every event is tagged/routed by VmInstanceId and display session.

## Multi-instance contract

Every VM has a stable VmInstanceId and independent process table, memory/runtime state, writable storage, property area, Binder context, virtual devices, GraphicsSession, buffer/fence registries and input route. Multiple VirtualMachineActivity tasks may coexist. Activity/Surface destruction detaches presentation only; it must not implicitly stop Guest Runtime. A VM's resource release cannot invalidate another VM's resources.

## Activity and runtime lifecycle

Activity and Guest Runtime are separate state machines. Surface creation attaches a target; resize updates display configuration; Surface destruction detaches the target; Activity recreation reattaches the existing display session. Activity stop is not a Guest pause command. Explicit user pause/stop/close operations are separate VM lifecycle transitions.

Background execution is best-effort under Android process, foreground-service, thermal and memory policies. A foreground service and notification may improve execution conditions but cannot guarantee process survival. Host process death recovery is conditional and must not be described as guaranteed.

## Isolation statement

This is a constrained userspace runtime, not a hardware-isolated VM. Guest UID 0 is virtual identity and never host root. Host SELinux, app sandbox, kernel policy, background limits and resource pressure remain authoritative.

## Detailed specifications

- GSI container and image parsing: 08–12.
- Metadata and boot analysis: 13–15.
- Import and storage: 16–17.
- Guest graphics and Activity display: 18_GUEST_GRAPHICS_DISPLAY_PIPELINE.md.
- Multi-instance Activity lifecycle: 19_MULTI_INSTANCE_ACTIVITY_LIFECYCLE.md.
