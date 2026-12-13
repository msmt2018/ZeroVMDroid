# Upstream Source Additions and Import Notes

This document records the additional source trees requested for ZeroDroid. The import workflow stores source snapshots under `third_party/upstream/<manifest-key>/`, with an `UPSTREAM.md` containing the actual checked-out commit.

## Newly registered sources

| Manifest key | Upstream | Intended research/use |
|---|---|---|
| `AEmulator-main` | [uxazu/AEmulator](https://github.com/uxazu/AEmulator) | Firmware import, legacy guest compatibility and device behavior reference. Not a production execution backend. |
| `AEmulator-Plus-main` | [somerandomusernam2/AEmulator-Plus](https://github.com/somerandomusernam2/AEmulator-Plus) | Fork-specific firmware and runtime research. Its build notes distinguish app builds from engine prebuilts. |
| `anbox-master` | [anbox/anbox](https://github.com/anbox/anbox) | Linux namespace/container lifecycle, host daemon and guest integration reference. Archived upstream. |
| `anbox-modules-master` | [anbox/anbox-modules](https://github.com/anbox/anbox-modules) | Historical Binder/ashmem kernel module reference. Do not assume these modules are suitable for current Android kernels. |
| `iDroid-main` | [tiann/iDroid](https://github.com/tiann/iDroid) | arm64 kernel-compatibility and syscall/interface adaptation research; not an Android Guest implementation. |
| `minijail-refs_heads_main` | [Android external/minijail](https://android.googlesource.com/platform/external/minijail) | Process sandboxing, namespace and seccomp policy reference. |
| `native-refs_heads_main` | [Android frameworks/native](https://android.googlesource.com/platform/frameworks/native) | Android native platform interfaces, Binder, graphics, input and windowing source. |
| `native-refs_heads_main-libs-binder` | Same repository, `libs/binder` subtree | Focused Binder source snapshot, imported separately using sparse checkout. |
| `proot-master` | [proot-me/PRoot](https://github.com/proot-me/PRoot) | ptrace-based userspace path/syscall compatibility reference. It is not a VM or hardware isolation boundary. |
| `RedMagicEMU-main` | [poohpiggy/RedMagicEMU](https://github.com/poohpiggy/RedMagicEMU) | Device-specific Android VM, Vulkan and media acceleration research. |
| `virtio-media-main` | [chromeos/virtio-media](https://github.com/chromeos/virtio-media) | VirtIO media protocol, guest driver and host virtual-device reference for camera/codec/V4L2 classes. |
| `waydroid-main` | [Waydroid/waydroid](https://github.com/Waydroid/waydroid) | Modern Android container lifecycle, namespace and integration reference. |
| `go-x-arch` | [go.googlesource.com/arch](https://go.googlesource.com/arch) | Go architecture metadata and instruction encoders/decoders. Useful for binary/ISA inspection tooling; not a required VM execution engine. |
| `xxhash` | [Cyan4973/xxHash](https://github.com/Cyan4973/xxHash) | Fast non-cryptographic content hashing for caches and integrity indexing. Never use as a cryptographic authenticity primitive. |
| `opencl-icd-loader-headers` | [KhronosGroup/OpenCL-ICD-Loader](https://github.com/KhronosGroup/OpenCL-ICD-Loader) | OpenCL ICD loader source. |
| `opencl-headers` | [KhronosGroup/OpenCL-Headers](https://github.com/KhronosGroup/OpenCL-Headers) | OpenCL API headers paired with the ICD loader. |
| `mbedtls` | [Mbed-TLS/mbedtls](https://github.com/Mbed-TLS/mbedtls) | TLS and cryptographic primitives where a separately reviewed TLS implementation is needed. |

## Pinned ANGLE ESSL compiler source

The existing `angle` source entry is pinned to:

```text
Repository: https://chromium.googlesource.com/angle/angle
Revision:   a03f7cbe9746a577b50629b78f10505744a40291
```

The ANGLE ESSL compiler implementation is part of the ANGLE source tree, principally under:

- `src/compiler/translator/` — ESSL parsing/translation, AST and shader translation passes.
- `src/compiler/preprocessor/` — shader preprocessor.
- `src/libANGLE/` — GL/EGL-facing state and shader/program integration.
- `src/libANGLE/renderer/` — renderer/backend integration.

The exact compiler target, generated sources and build dependencies must be taken from the pinned revision's GN/build files; do not copy only the translator directory and assume it is independently buildable. The requested `angle-native-image-compiler.txt` filename was mentioned, but no file with that content was attached. This note therefore records the source location and pin, not a fabricated copy of that file.

## License and notice handling

- **ANGLE:** retain the upstream BSD-style license, copyright notices and third-party notices. The revision is a source pin, not a license grant beyond the upstream terms.
- **xxHash:** the supplied notice identifies the BSD 2-Clause license and copyright © 2012–2021 Yann Collet. Preserve the notice and disclaimer.
- **OpenCL ICD Loader / OpenCL-Headers:** the supplied license text identifies Apache-2.0 and Khronos Group copyright. Include the license and required NOTICE/attribution material with redistributed source or binaries.
- **Mbed TLS:** the supplied notice identifies a dual `Apache-2.0 OR GPL-2.0-or-later` license. Record the selected license for each distributed build; do not silently treat it as Apache-only.
- **Waydroid:** its upstream repository identifies the project as GPL-3.0. Preserve its LICENSE and audit whether any integration or distribution creates a derivative-work obligation. The LineageOS-based Android images are separate artifacts with their own component-level licenses; do not label all guest images Apache-2.0.
- **Anbox, PRoot and other imported projects:** license obligations are repository-specific. Import the original LICENSE/COPYING/NOTICE files unchanged and audit transitive dependencies before linking or redistributing.

The supplied OpenCL and Mbed TLS license texts are retained as source evidence in the conversation attachments; they are not substitutes for the complete upstream license files in each imported repository.

## Runtime architecture boundaries

These repositories are references and source inputs, not interchangeable backends:

- Anbox and Waydroid are Linux container-oriented projects. They share the host kernel and must not be represented as independent Guest Kernel VMs.
- PRoot uses ptrace-based syscall/path mediation. It does not provide a hardware virtualization boundary, independent guest kernel, or pKVM isolation.
- Minijail is a sandboxing launcher/library for processes. It is useful for defense-in-depth but is not a complete hostile-code sandbox by itself.
- Binder source in `frameworks/native/libs/binder` is userspace IPC code; it does not replace the Binder kernel driver or Guest Binder device.
- VirtIO Media is a protocol/device implementation reference. It requires matching host and guest implementations and a compatible V4L2/media pipeline.
- AEmulator and its forks are research references only. Any QEMU-derived code is excluded from ZeroDroid's production VMM core by project policy.
- Go `x/arch` and xxHash are supporting libraries/tools, not VM execution engines.
- ANGLE ESSL compiler is a shader translation/compiler component, not a native image compiler for ROM/partition images.

## Import workflow behavior

The manifest format supports optional fields:

```text
name<TAB>clone-url<TAB>description[<TAB>revision[<TAB>sparse-path]]
```

Each manifest row is handled by its own matrix job. The job clones only its assigned upstream, checks out the pinned revision when present, optionally uses sparse checkout for the requested subtree, materializes Git LFS objects, commits the source snapshot, pushes it to the target branch, and removes its temporary clone through an EXIT cleanup trap. The native Binder subtree uses sparse checkout to avoid storing a second full frameworks/native tree.

A successful workflow run is required before treating these repositories as downloaded and present in `third_party/upstream`.


## ZeroDroid technology stack alignment

| Area | Technology/source | Role and boundary |
|---|---|---|
| Guest ROM | Waydroid source + separately selected LineageOS/GSI images | Waydroid is a Linux container implementation and a guest image/integration reference. It does not provide an independent Guest Kernel VM. ROM images are tracked and licensed separately from the Waydroid launcher. |
| GPU acceleration | Android gfxstream, Mesa, ANGLE | gfxstream/Mesa provide graphics virtualization and driver reference code; ANGLE provides GL/GLES shader translation. Validate the actual renderer/backend and guest-host protocol pairing before integration. |
| 32-bit compatibility | Native ZeroDroid CPU/ABI compatibility layer, with architecture metadata and decoder support | 32-bit guest execution must be an explicit CPU/ISA backend capability. Go `x/arch` supplies instruction encoders/decoders and architecture metadata for tooling; it is not a CPU emulator or VMM. |
| Android app | Jetpack Compose Material 3, Hilt, Room | Compose Material 3 is the UI toolkit; Hilt provides dependency injection; Room persists app-side metadata, profiles, jobs and library indexes. These do not implement guest execution. |
| Isolation / sandbox | Minijail, seccomp, namespaces, SELinux and capability checks | Defense-in-depth around host-side helpers and processes. Do not claim these provide pKVM isolation unless the actual platform backend proves it. |

### QEMU policy

QEMU is **not** ZeroDroid's production root engine. This project explicitly keeps its production execution core independent of QEMU/AEmulator reuse. QEMU may be used as an external differential-test/reference environment where useful, but must not become a runtime dependency or be embedded as the VM execution backend.

A 32-bit guest capability is not achieved by adding the QEMU repository to the root of the stack. It requires an explicitly implemented and tested execution path (for example, a compatible hardware virtualization mode, or a separately engineered instruction translation/emulation backend), including ABI, exception, memory, interrupt, timer and device semantics. Go `x/arch` can assist disassembly/encoding tests but cannot supply those execution semantics.

### Waydroid and LineageOS image licensing

The Waydroid launcher repository is GPL-3.0 according to its upstream repository metadata and README. The Android image it obtains is a separate LineageOS-based image containing many components with different licenses and notices. Keep:
- Waydroid source license and notices;
- LineageOS manifest/build provenance;
- per-component Android source licenses and NOTICE files;
- proprietary vendor blobs and redistribution permissions;
as separate records. Do not apply a blanket Apache-2.0 label to the entire image.


## DroidVM 多 Hypervisor Android VM 参考实现

| 项目 | 上游 | ZeroDroid 研究用途 |
|---|---|---|
| DroidVM | [Droid-VM/DroidVM](https://github.com/Droid-VM/DroidVM) | Android Root VM 管理器；研究 Gunyah、GenieZone、KVM 设备适配、App/daemon 分层、VirtIO、磁盘、网络和显示 |
| DroidVM-Daemon | 由 DroidVM 的 daemon submodule 固定引用 | 原生 daemon 生命周期、RPC、资源管理和设备模型 |
| DroidVM-WebUI | 由 DroidVM 的 webui submodule 固定引用 | Web 控制台与 daemon API 的分层参考 |
| DroidVM-Prebuilts | 由 DroidVM 的 app/src/main/assets/prebuilts submodule 固定引用 | 仅用于工件来源、ABI、版本和许可证审计；不作为 ZeroDroid 可复现构建结果 |

源码导入配置位于 sources/research-repositories.tsv，自动导入工作流为 .github/workflows/import-droidvm-research.yml，目标快照目录为 third_party/upstream/DroidVM-master/。导入 revision 固定为 5412389651e3077bbac2614c1f8ab269d2d97c4a。完整研究边界见 docs/research/DROIDVM_RESEARCH_NOTES.md。

注意：上游 README 声明 GPL-3.0；子模块和预编译组件必须分别审计许可证。DroidVM 的 QEMU 集成仅作为参考，不进入 ZeroDroid 生产执行核心。Gunyah、GenieZone、KVM 也不能仅凭设备节点存在就标记为可用，必须验证创建 VM、内存/IRQ/vCPU 操作和 Guest 启动。


## Qualcomm Gunyah source set

The following official repositories are registered as separate source snapshots. Their revisions are pinned in `sources/upstream-repositories.tsv` so a workflow run is reproducible:

| Manifest key | Upstream | Role | License baseline |
|---|---|---|---|
| `gunyah-hypervisor` | [quic/gunyah-hypervisor](https://github.com/quic/gunyah-hypervisor) | Type-1 Hypervisor core and hypercall interface research | BSD-3-Clause |
| `gunyah-resource-manager` | [quic/gunyah-resource-manager](https://github.com/quic/gunyah-resource-manager) | Root VM resource manager, VM lifecycle, memory partitioning and inter-VM communication | BSD-3-Clause |
| `gunyah-c-runtime` | [quic/gunyah-c-runtime](https://github.com/quic/gunyah-c-runtime) | Minimal runtime used by the Gunyah Resource Manager | Verify repository LICENSE at pinned revision; preserve verbatim |
| `gunyah-support-scripts` | [quic/gunyah-support-scripts](https://github.com/quic/gunyah-support-scripts) | Setup/build scripts and integration notes | BSD-3-Clause |

These repositories are source research inputs, not a ready-to-use Android phone backend. The upstream build documentation may mention QEMU as a development/FVP test target; that does not authorize importing or linking QEMU into ZeroDroid. ZeroDroid's production VMM remains independent of QEMU/AEmulator.

## MediaTek GenieZone (GZVM) source location

GZVM is deliberately **not** added as a second full kernel clone. The existing `android-common-kernel` entry already imports Android Common Kernel, where the driver and documentation live:

- `drivers/virt/geniezone/` — Host kernel driver implementation;
- `Documentation/virt/geniezone/` — driver and hypervisor documentation;
- `include/uapi/linux/` — UAPI declarations, where present in the selected kernel revision.

The driver is MediaTek ARM64-specific. A source tree containing GZVM code does not prove that a particular phone ships the matching firmware, enabled kernel config, accessible device node or usable permissions. Implement a dedicated `GzvmBackend`; never reinterpret GZVM ioctls as KVM ioctls.

## Import workflow guardrails

- The source manifest is `sources/upstream-repositories.tsv`; the active importer is `.github/workflows/import-upstream-sources.yml`.
- Optional manifest field 4 pins an exact tag/ref/commit. For reproducible production integration, use a full commit SHA and record the corresponding upstream license state.
- The importer materializes source trees at `third_party/upstream/<manifest-key>/`, writes `UPSTREAM.md`, retains upstream license files and cleans temporary clones. A directory name alone is not proof of a successful import; check the workflow run and imported commit metadata.
- Gunyah sources are kept separate because the Hypervisor, Resource Manager, and C Runtime have separate build roles and license files.
- Native GLES/Vulkan vendor drivers are not added as clone targets: they are device-provided runtime components, not a single redistributable upstream source tree. The app must discover and use supported host APIs at runtime.
