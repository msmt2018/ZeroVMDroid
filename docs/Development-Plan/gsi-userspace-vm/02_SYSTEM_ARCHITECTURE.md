# System Architecture

## Architecture contract

ZeroDroid uses a userspace execution backend. Guest ARM64 instructions execute natively on the host ARM64 CPU where the execution model permits; selected Guest syscalls and Android kernel-facing interfaces are captured, translated, emulated, redirected or denied. The design does not claim to instantiate a separate Linux kernel.

## Six logical layers

1. **Host Android Runtime** — App sandbox, NDK, JNI, native threads, file access grants, host sockets, EGL/Vulkan, lifecycle and diagnostics.
2. **Virtual Hardware** — block/storage, display, input, audio, network, graphics allocation and device-node adapters.
3. **Guest Execution Engine** — ARM64 entry/runtime, ELF loader, linker support, process/thread, memory, signal, FD, futex and syscall dispatch.
4. **Android Compatibility** — Binder, properties, ashmem/memfd, logging, init, APEX, SELinux compatibility and HAL services.
5. **GSI Import and Boot Management** — artifact parsing, image readers, metadata, version profiles, instance storage and boot diagnostics.
6. **Host UI and Instance Management** — import UX, VM lifecycle, multiple independent Activities, display sessions, input and settings.

These are logical layers, not a claim that every layer already exists in the repository.

## Guest boot path

Official artifact → safe extraction and validation → image/filesystem inspection → GSI profile → isolated instance storage → Guest execution environment → init → required device and compatibility services → servicemanager/Binder → apexd and other version-dependent services → Zygote → SystemServer → SurfaceFlinger → Launcher.

The actual init ordering must come from the target image's init RC files, APEX RC files, properties and service dependencies. A planner may analyze and diagnose but must not replace Android init with a hand-written fixed service order.

## Syscall policy

Each syscall is classified as PASS_THROUGH, EMULATE, REDIRECT, TRANSLATE, DENY or UNSUPPORTED. The classification must include ABI, argument layout, return value, errno, blocking behavior, cancellation, signal interaction and concurrency semantics. No assumption is made that seccomp/SIGSYS can intercept every syscall in every host environment.

## Display and input

Guest rendering must terminate in a per-instance display session. The target chain is Guest graphics API/driver → Guest buffers and synchronization → transport/bridge → Host renderer → Activity-owned Android Surface. Host MotionEvent/KeyEvent input is transformed and routed to the matching Guest instance. No frame-by-frame Bitmap transfer through Compose state.

## Multi-instance contract

Every VM has a stable instance ID and independent process table, memory/runtime state, storage, property area, Binder context, virtual devices, graphics session, buffer/fence registries and input route. Multiple VirtualMachineActivity tasks may coexist. Activity/Surface destruction detaches presentation only; it must not implicitly stop the Guest runtime. GPU hardware may be shared through a host scheduler.

## Isolation statement

This is a constrained userspace runtime, not a hardware-isolated VM. Host process death, Android background restrictions, SELinux and resource pressure remain possible failure modes. Recovery must be designed and tested rather than promised.
