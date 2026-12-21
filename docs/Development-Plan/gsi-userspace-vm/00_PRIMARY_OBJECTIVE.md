# ZeroDroid — Primary Objective

> Authoritative product objective, updated 2026-12-21. Requirements are targets, not implemented or validated claims.

## Product definition

ZeroDroid is an Android-hosted ARM64 userspace execution environment intended to run official Google/AOSP Android GSI userspace on ARM64 Android devices. Guest ARM64 userspace instructions execute natively where compatible; selected syscalls and Android kernel-facing interfaces are mediated by a compatibility runtime. This primary track shares the Host Linux kernel and does not boot an independent Guest Linux kernel.

## Fixed target

- Host: ARM64 Android application.
- Guest userspace ABI: arm64-v8a.
- Images: official AOSP GSI and official Google GMS GSI.
- Version research target: Android 8.0, 8.1 and 9–18. Availability and qualification are tracked per exact artifact; this is not a claim that every version has a current official image.
- Android 8/8.1: separate legacy profile; do not assume the post-Treble boot contract.
- Runtime: native ARM64 userspace engine, syscall compatibility, userspace Binder-compatible service, Android compatibility services and Guest-to-Host graphics bridge.
- Host root, KVM, AVF, Gunyah and GZVM are not prerequisites for this userspace track.

## Non-claims

This is not a hardware VM and does not provide an independent Guest kernel, Guest EL1/EL2, independent kernel scheduler or Hypervisor-grade isolation. Guest UID 0 is virtual identity, never Host root. Host SELinux, app sandbox, kernel policy, process limits and background restrictions remain authoritative.

A separate Guest Kernel/Hypervisor research track may investigate AVF/KVM/Gunyah/GZVM. It must keep separate execution, Binder, artifact, security and acceptance contracts and must not be silently presented as the userspace engine.

## Completion definition

A GSI version is supported only after the exact official artifact identity and SHA-256 are recorded and the relevant import, runtime, framework, display, input, persistence and isolation acceptance suite passes. An ELF launch or image parser pass is not a complete Android boot claim.

## Document authority

- Scope: [01_SCOPE_AND_NON_GOALS.md](01_SCOPE_AND_NON_GOALS.md)
- Architecture: [02_SYSTEM_ARCHITECTURE.md](02_SYSTEM_ARCHITECTURE.md)
- Dependencies: [03_MODULE_DEPENDENCY_GRAPH.md](03_MODULE_DEPENDENCY_GRAPH.md)
- Source map: [04_SOURCE_FILE_MAP.md](04_SOURCE_FILE_MAP.md) and [21_SOURCE_FILE_MAP_DETAILED.md](21_SOURCE_FILE_MAP_DETAILED.md)
- Integrated roadmap: [20_MASTER_DESIGN_AND_IMPLEMENTATION_PLAN.md](20_MASTER_DESIGN_AND_IMPLEMENTATION_PLAN.md)
