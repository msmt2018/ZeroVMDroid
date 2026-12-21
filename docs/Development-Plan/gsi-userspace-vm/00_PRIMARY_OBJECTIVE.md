# ZeroDroid — Primary Objective

## Status

Document baseline: 2026-12-21. This is the authoritative product objective for the GSI userspace VM workstream. Requirements are targets, not claims of implemented or validated functionality.

## Product definition

ZeroDroid is an Android-hosted, ARM64 userspace virtual machine project intended to run official Google/AOSP Android Generic System Images (GSI) without requiring host root or a hardware virtualization backend.

The target is a complete Guest Android userspace boot and interactive system experience: Guest init, core services, Binder IPC, Zygote, SystemServer, SurfaceFlinger, Launcher, application installation/execution, display, input, storage, networking and audio, subject to per-version qualification.

## Fixed target

- Host: Android application on ARM64 Android devices.
- Guest ABI: arm64-v8a.
- Android targets: 8.0, 8.1, 9, 10, 11, 12, 12L, 13, 14, 15, 16, 17 and 18.
- Firmware: official AOSP and official Google GMS GSI artifacts only.
- Primary backend: native ARM64 guest execution with syscall capture and compatibility runtime.
- Binder: userspace Binder-compatible service.
- Graphics: Guest-to-Host graphics bridge.
- Host requirements: no root, KVM, AVF, Gunyah or GZVM prerequisite for the userspace backend.

Android version inclusion means a research and qualification target. It does not mean that an official artifact exists for every listed release or that compatibility has already been demonstrated.

## Completion definition

A release may claim support for a specific GSI only when its exact artifact identity and checksum are recorded and the relevant acceptance suite passes. The highest-level acceptance requires successful framework boot, visible Launcher, working input, persistent guest data and stable application execution.

## Non-claims

The userspace backend is not a hardware VM and does not provide pKVM-grade isolation. Native ARM64 execution does not create an independent Linux kernel. Host UID, SELinux, app sandbox and kernel restrictions remain authoritative. Background execution and multi-instance capacity are device-dependent and must be measured.

## Authority

Detailed scope: [01_SCOPE_AND_NON_GOALS.md](01_SCOPE_AND_NON_GOALS.md). Architecture: [02_SYSTEM_ARCHITECTURE.md](02_SYSTEM_ARCHITECTURE.md). Execution sequence: [56_IMPLEMENTATION_ROADMAP.md](56_IMPLEMENTATION_ROADMAP.md).
