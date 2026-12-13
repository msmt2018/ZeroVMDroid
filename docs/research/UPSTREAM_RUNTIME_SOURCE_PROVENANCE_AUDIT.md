# Runtime Upstream Source Provenance Audit

> Status: Phase 1 — repository identity, pinned revisions, project-declared ancestry, architecture classification, and high-risk provenance findings. This is **not** a completed file-by-file audit. No source file is marked as fully origin-verified unless a source-level comparison has been performed.

## 1. Scope and evidence rules

Target snapshot root: `third_party/upstream/` in `msmt2018/ZeroVMDroid`, branch `main`.

Requested snapshot names:
- `AEmulator-main`
- `AEmulator-Plus-main`
- `anbox-master`
- `iDroid-main`
- `waydroid-main`
- `wayondroid-main` (not found under this exact name in the inspected paths)

Evidence hierarchy used in this report:
1. The local snapshot's `UPSTREAM.md` for the imported repository URL and exact imported commit.
2. Source-tree README, NOTICE, LICENSE, build instructions and audit documents.
3. Source-level copyright/SPDX headers, comments, generated-code markers, vendored notices and submodule references.
4. Git history and exact upstream source comparison. The import note says Git metadata is not copied, so local history is unavailable from the snapshot itself; use the pinned commit and compare against the upstream repository.
5. Binary-to-source build reproducibility and hash matching.

A project README or source-directory name is not sufficient to establish that every file is original or upstream-derived. Similar names or behavior are not proof of code copying. Each file must eventually be assigned one of: `UPSTREAM_EXACT`, `UPSTREAM_MODIFIED`, `FORK_LOCAL`, `GENERATED`, `BINARY_ONLY`, `LICENSE_REVIEW`, or `ORIGIN_UNKNOWN`, with evidence.

## 2. Snapshot identity and immutable revisions

| Snapshot | Declared upstream | Imported commit | Identity evidence |
|---|---|---|---|
| AEmulator-main | https://github.com/uxazu/AEmulator.git | `3b97ed585e484395c455aca7338d7ddcbf955d9f` | `UPSTREAM.md` |
| AEmulator-Plus-main | https://github.com/somerandomusernam2/AEmulator-Plus.git | `98576099b268ccd6fc6c4cce848b77b8e6c71da6` | `UPSTREAM.md` |
| anbox-master | https://github.com/anbox/anbox.git | `ddf4c57ebbe3a2e46099087570898ab5c1e1f279` | `UPSTREAM.md` |
| iDroid-main | https://github.com/tiann/iDroid.git | `5775efd83bc1bc557af4d16ecc0c73ba5f9712b8` | `UPSTREAM.md` |
| waydroid-main | https://github.com/Waydroid/waydroid.git | `a1a1936a7ed74e1537deeb3420302997869d8a4d` | `UPSTREAM.md` |
| wayondroid-main | Not established | Not established | `UPSTREAM.md` and `README.md` returned not found at this path |

The import notes state that snapshots are materialized source trees and that Git metadata is not copied. Therefore the commit pins identify the source revision, but they do not preserve local `.git` history. To reconstruct file-level ancestry, fetch the exact upstream commit and compare paths/content, including submodules and LFS objects.

## 3. Executive technical classification

| Project | Runtime model | Kernel boundary | Relevance to ZeroDroid |
|---|---|---|---|
| AEmulator | Mixed legacy emulation and native ARM64 guest userspace compatibility, with project-specific kernel/syscall adaptation | Not a hardware VM boundary; README describes patched QEMU for older 32-bit firmware and an engine kernel/syscall layer for newer firmware | Firmware parser, init-plan construction, guest ABI adaptation, Binder replacement, GL bridge and HAL compatibility research only |
| AEmulator Plus | Fork/derivative of AEmulator Sunset and AEmulator, with expanded importers and compatibility features | Not a hardware VM boundary; README describes patched QEMU for legacy ARM code | Same research areas as AEmulator; especially useful for studying the evolution of compatibility patches and prebuilt provenance risks |
| Anbox | Linux container runtime using namespaces, LXC, host daemon and session manager | Shares the host Linux kernel; no independent Guest Kernel | Container lifecycle, namespaces, host service IPC, display integration and hardware proxy design |
| iDroid | Native ARM64 Darwin/iOS userspace execution with an XNU-compatible syscall/Mach/IOKit layer called `ikernel` | No hypervisor and no XNU kernel boot according to its README/architecture document | Deep syscall compatibility, process model, shared kernel state, device registry, graphics translation and host integration research; not an Android Guest implementation |
| Waydroid | Linux container runtime for Android, with namespace isolation and host hardware access | Shares the host Linux kernel; no independent Guest Kernel | Modern container setup, Android image integration, namespaces and host/guest integration |
| wayondroid-main | Unresolved | Unresolved | No conclusions until the exact directory/repository is identified |

## 4. AEmulator-main

### 4.1 Directly established ancestry

The local README states that AEmulator is based on the original SENSES emulator:
- https://github.com/Istratii-tech/SENSES

It also credits the HTC Desire HD and HTC One M7 emulator engine as the foundation. This establishes a project-declared ancestry for the engine, but does not prove that every current source file is copied from SENSES.

The README describes:
- Android 2.3–4.4 legacy firmware using a patched user-mode QEMU path.
- Android 5.0–17 ARM64 guest programs running natively on the phone's ARM64 cores.
- A per-Android-version engine kernel/syscall adaptation layer.
- A Binder daemon replacing the guest kernel Binder driver.
- A GL bridge forwarding graphics to the phone GPU.
- Guest audio HAL/audio-policy wrappers and an LD_PRELOAD shim.
- Firmware import and boot-init-script analysis to produce a service start plan.

These are project-declared architecture statements. They require source verification before being treated as proven implementation behavior.

### 4.2 Components to inspect file by file

| Area | Required source review | Provenance question |
|---|---|---|
| Firmware import | ZIP/TAR/TGZ/OTA/sparse/system image parsers; boot image readers; payload readers | AOSP utility reuse, third-party library, or local parser? |
| Boot analysis | boot image extraction, init.rc parser, fstab/property parsing, service plan generation | Is logic derived from Android tools, existing emulator code, or original? |
| Native engine | per-Android-version syscall interception/translation, process launcher, memory mapping | Is it SENSES engine code, AEmulator rewrite, or upstream Linux/AOSP code? |
| Binder replacement | Binder daemon, client protocol, transaction/object handling | Is it compatible reimplementation, forked Binder code, or a project-specific protocol? |
| Graphics | guest GLES/Vulkan libraries, GL bridge, host renderer | Identify Android QEMU/emugl lineage and exact source revisions |
| Audio | guest HAL, audio policy wrapper, host AudioTrack/AudioRecord bridge | Map to AOSP HAL templates, vendor code, or local shims |
| Input/network | touch, key, socket, TLS proxy, network adaptation | Trace each interface and protocol |
| Android UI | firmware library, VM controls, lifecycle, logs | Identify local app code vs copied UI libraries |
| Assets | bundled engine binaries, guest libraries, firmware support assets | Match every binary to a source revision and reproducible build |

### 4.3 ZeroDroid boundary

Do not import patched QEMU or AEmulator's execution engine into ZeroDroid production. The safe research outputs are parser behavior, init dependency analysis, compatibility test cases, protocol observations and source-provenance records. AEmulator's native ARM64 compatibility model is not a substitute for an independently booted Guest Kernel.

## 5. AEmulator-Plus-main

### 5.1 Directly established fork chain

The local README and `docs/build-source.md` identify the lineage:
1. `somerandomusernam2/AEmulator-Plus`
2. Modified fork of `drel4/AEmulator-Sunset`
3. Sunset is itself a fork of `uxazu/AEmulator`

The README credits additional contributors for features such as ZTE MMI image support, SIM configuration, Wi-Fi, camera, microphone, host battery reporting, Mali support and ROM catalog maintenance. These credits are leads for attribution, not a per-file authorship proof.

### 5.2 Important build/provenance findings

The local `docs/build-source.md` explicitly distinguishes the application APK build from a complete engine rebuild:
- The release app build uses checked-in engine prebuilts.
- Native scripts rebuild only the listed helper/native components.
- It explicitly warns that the APK build does not rebuild all native assets automatically.

The local `docs/license-audit.md` records unresolved engine provenance, including legacy Binder/GL bridge/engine binaries and guest assets whose exact source/build mapping was not established by that audit. It also records that several audio HAL libraries became source-backed, while emphasizing that source presence alone does not prove a binary/source match.

This is a high-priority audit issue. Every bundled ELF/JAR/helper binary needs:
- SHA-256 and ELF/ABI/SONAME/build-id metadata;
- exact source repository and immutable commit;
- local patch set and build flags;
- compiler/toolchain version;
- build script and dependency lock;
- license and notice;
- reproducible or at least independently matched source-to-binary evidence.

Do not infer that a binary is covered merely because the repository has a GPL-3.0 top-level license or a source file with a similar name.

### 5.3 ZeroDroid boundary

The Plus fork is a valuable source of firmware compatibility cases and adaptation patterns, but its QEMU-derived components are excluded from ZeroDroid production. Do not copy binaries or source modules until each file's lineage, license and build reproducibility are verified.

## 6. Anbox

### 6.1 Runtime architecture established by local README/docs

The local README describes Anbox as a Linux container-based Android runtime using Linux namespaces (user, PID, UTS, network, mount and IPC). It says host hardware access is mediated by the Anbox daemon and explicitly references Android QEMU emulator graphics code for OpenGL ES acceleration.

The local `docs/runtime-setup.md` describes two primary host-side components:
- Container manager: creates and maintains the LXC environment.
- Session manager: integrates the Android container with the logged-in Linux desktop session, communicates over sockets, and maps Android applications to desktop windows.

The documentation identifies Android hwcomposer integration and source locations such as:
- `android/hwcomposer`
- `src/anbox/graphics/layer_composer.cpp`
- `src/anbox/wm/manager.cpp`

The local README states that Anbox is no longer actively maintained and points users toward Waydroid for the Linux desktop container use case.

### 6.2 Source groups to trace

- LXC/container setup and namespace configuration.
- Container manager and lifecycle state machine.
- Session manager and socket protocol.
- D-Bus interfaces and host service APIs.
- Android image build/patch set and init configuration.
- Binder/ashmem kernel module dependencies (historical; inspect separately from the main Anbox tree).
- Hwcomposer, layer composition and Android WindowManager mapping.
- OpenGL ES/emugl integration and its Android QEMU upstream references.
- Audio/input/network integration.
- Snap packaging, systemd integration and distribution-specific scripts.

### 6.3 ZeroDroid boundary

Anbox shares the host kernel. Its namespace model is not a virtual machine, does not boot a separate Guest Kernel and does not create Stage-2 isolation. Its lifecycle and integration architecture may inform a host-side service, but it cannot be presented as the Guest VM implementation.

## 7. iDroid

### 7.1 Architecture established by local docs

The local README and `docs/architecture.md` describe iDroid as native ARM64 execution of iOS/Darwin userspace on Android, without CPU emulation or a hypervisor. The project says `ikernel` stands in for Apple's XNU kernel.

The architecture document describes:
- `kernel/`: static C++20 ARM64 `ikernel`.
- `seccomp` interception of guest system-call instructions and handling of BSD calls, Mach traps, Mach IPC, MIG requests, kqueue/kevent, pthread workqueue and IOKit.
- Linux processes created with `fork`, with cross-process kernel-like state held in a shared memory arena.
- `tools/fwprep`: Go firmware preparation tool, with cgo for LZFSE and zlib.
- Device-tree-derived IOKit registry generation.
- Android app host integration for display, touch, motion sensors, audio, haptics, battery and networking.
- Optional GPU rendering through `reims-vgpu` and `metal2vulkan`.

### 7.2 Declared external code

The local README explicitly identifies:
- `steelbrain/reims-vgpu`
- `metal2vulkan`
- `blacktop/aea` (used under `tools/fwprep/aea/`, MIT according to the README)

The local README also states that `gpu/patches/` contains modifications to reims-vgpu and metal2vulkan, and that `gpu/sources.lock` pins the source commits used for the bundled GPU components. These pinned sources and patches must be compared independently.

The project says `kernel/gen/` contains syscall and MIG routine names drawn from tables in Apple's open-source XNU, and that `gpu/bundle/compat/` declares selected compatibility symbols/records. Names and interface declarations are not equivalent to importing the XNU kernel implementation.

### 7.3 Components to inspect file by file

- `kernel/`: seccomp filter setup, syscall dispatch, BSD compatibility, Mach IPC, ports/rights/messages, MIG dispatch, VM/memory handling, process state, kqueue, IOKit, device registry, sockets and host links.
- `kernel/gen/`: generated syscall/MIG identifiers; compare against exact XNU tables and record generator/source revision.
- `tools/fwprep/`: IPSW/AEA/APFS/LZFSE readers, extraction, dyld shared cache rebasing, ISA compatibility patching, device tree and registry generation.
- `gpu/`: source lock, patches, compatibility declarations, host bridge, Vulkan translation, AHardwareBuffer presentation, build scripts and tests.
- `guest/`: audio, DNS, installer and other guest-side services/drivers; identify which are iDroid-written and which derive from Darwin/XNU/Apple interfaces.
- `app/`: Android process lifecycle, panel/display/input, sensors, audio, haptics, battery and networking bridges.
- `scripts/`, `tests/`, Docker assets: build and test reproducibility, host/Android differences, privileged test assumptions.

### 7.4 ZeroDroid boundary

iDroid is not an Android Guest Kernel and not a hardware VM. Its syscall compatibility architecture is conceptually relevant to user-space compatibility research, but its Darwin ABI, Mach IPC, IOKit and firmware assumptions differ substantially from Android Linux. Do not transplant its code as an Android guest kernel implementation.

## 8. Waydroid

### 8.1 Architecture established by local README

The local README describes Waydroid as a Linux namespace-based container runtime for a full Android system on GNU/Linux. It identifies user, PID, UTS, network, mount and IPC namespaces, and says the Android system inside the container has direct access to needed hardware. It identifies the shipped Android runtime image as LineageOS-based.

### 8.2 Source groups to trace

- Python entry points, CLI and service management.
- Container configuration and namespace setup.
- Binder device discovery and kernel feature checks.
- Android image download, extraction, mounting and updates.
- Host/guest property and configuration generation.
- Session/display integration and Wayland protocols.
- Audio/input/network integration.
- udev/systemd/dbus integration and distribution packaging.
- SELinux policy and permission boundaries.
- Image provenance and LineageOS manifest/build lineage.

### 8.3 ZeroDroid boundary

Waydroid is a container, not a VM. It shares the host kernel and cannot supply an independent Guest Kernel, KVM/Gunyah/GZVM backend, Stage-2 page tables or virtual interrupt controller. Its container lifecycle and Android integration remain useful references.

## 9. wayondroid-main: unresolved identity

No `third_party/upstream/wayondroid-main/README.md` or `UPSTREAM.md` was found at the requested path. The repository's existing source registration document instead lists `waydroid-main` as the Waydroid source snapshot.

Do not silently treat `wayondroid-main` as a spelling variant. Before adding a sixth/seventh project entry, establish the exact repository URL, snapshot directory and imported commit. If the intended project is Waydroid, the existing `waydroid-main` entry already covers it.

## 10. Cross-project findings relevant to ZeroDroid

1. Container runtime is not hardware virtualization. Anbox and Waydroid share the host kernel.
2. A syscall compatibility layer is not a Guest Kernel. iDroid's `ikernel` answers Darwin interfaces; it does not boot an Android Linux kernel.
3. Native ARM64 execution is not automatically a VM. A process running guest ARM64 code under Linux still shares the host kernel unless a real hypervisor boundary exists.
4. Firmware import success is not Guest boot success. Importers, init parsers and service-plan generators are useful, but they do not prove kernel, interrupt, memory or device virtualization.
5. Graphics bridge source must be audited as a complete protocol pair. Guest driver, host daemon, buffer transport, fence semantics, formats/modifiers and lifetime management must match.
6. Bundled prebuilt binaries are a major provenance risk. A source repository containing build scripts for some components does not establish the origin of every packaged ELF/JAR.
7. License must be tracked per component and per binary. A repository-level GPL declaration is not proof that every bundled asset has corresponding source or compatible licensing.
8. QEMU-derived source is excluded from ZeroDroid's production VMM by project policy. It may be analyzed as an external comparison target only.

## 11. Required file-by-file audit deliverables

The next audit phase must produce one inventory per snapshot with one row per file:
- repository-relative path;
- file type and size;
- SHA-256;
- SPDX/copyright header;
- generated/vendor/binary classification;
- probable upstream and exact source path;
- pinned upstream commit and source match result;
- local modifications/diff summary;
- license and required notice;
- build target/toolchain, if applicable;
- ZeroDroid relevance (reuse, protocol reference, tests only, exclude);
- evidence URL and confidence.

Required automated checks:
- full recursive file inventory, including hidden files and symlinks;
- submodule and Git LFS inventory;
- source header/SPDX scan;
- binary inventory (`file`, ELF headers, build-id, SONAME, ABI, dynamic dependencies, SHA-256);
- generated-code markers and generator identification;
- dependency/build manifest inventory;
- exact upstream commit checkout and file-content comparison;
- fork-vs-parent diff for AEmulator Plus;
- SENSES-to-AEmulator comparison where the original repository is accessible;
- source-to-binary rebuild/hash comparison where build inputs are available.

The final report must not claim “every file reviewed” until the inventory covers every path and each file has a recorded review status. Missing upstream source, inaccessible history, non-reproducible binaries and unknown license state must remain explicit findings.

## 12. Source evidence read in Phase 1

The following local snapshot documents were directly read:
- `third_party/upstream/AEmulator-main/README.md`
- `third_party/upstream/AEmulator-main/UPSTREAM.md`
- `third_party/upstream/AEmulator-Plus-main/README.md`
- `third_party/upstream/AEmulator-Plus-main/UPSTREAM.md`
- `third_party/upstream/AEmulator-Plus-main/docs/build-source.md`
- `third_party/upstream/AEmulator-Plus-main/docs/license-audit.md`
- `third_party/upstream/anbox-master/README.md`
- `third_party/upstream/anbox-master/UPSTREAM.md`
- `third_party/upstream/anbox-master/docs/runtime-setup.md`
- `third_party/upstream/iDroid-main/README.md`
- `third_party/upstream/iDroid-main/UPSTREAM.md`
- `third_party/upstream/iDroid-main/docs/architecture.md`
- `third_party/upstream/waydroid-main/README.md`
- `third_party/upstream/waydroid-main/UPSTREAM.md`
- `docs/development/UPSTREAM_SOURCE_ADDITIONS.md`
- `sources/upstream-repositories.tsv`

This is a document-level first pass. It does not satisfy the per-source-file inventory requirement in Section 11.
