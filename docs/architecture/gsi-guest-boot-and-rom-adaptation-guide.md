# GSI Guest 启动、AVF 边界与 ROM 适配工程指南

> 状态：技术设计指南。本文不表示当前仓库已实现完整 Guest VM、镜像转换器或 AVF 调用链。可启动结论必须由目标 ROM/Host 的实测日志与验收记录支撑。

## 1. 目标与定义

ZeroVMDroid 要将用户导入的 GSI/ROM 分区作为 Guest Android 系统层，配套匹配的 Guest Kernel、启动工件、虚拟设备、HAL/图形/IPC 兼容工件和独立持久化数据层，在明确支持的 Host/Guest 组合上启动 Android。

- **GSI**：通用 Android system image，主要面向 Treble/VTS/CTS-on-GSI。它不是完整 VM 磁盘或启动工件包。
- **AVF**：Android Virtualization Framework，提供 VM 生命周期管理和安全虚拟执行环境相关组件。
- **pKVM**：Host kernel 启动链中的 EL2 hypervisor 能力，不是放在 system.img 内便能由 App 自行启动的二进制。
- **Microdroid**：AVF 的轻量 Android Guest OS，和完整 GSI Android Framework Guest 的目标不同。
- **VMM**：创建 Guest RAM/vCPU、加载启动工件并实现虚拟设备后端的虚拟机监控器。
- **A1 shared-kernel container**：复用 Host Kernel 的用户态兼容容器，不是独立 Guest Kernel VM。
- **A2-HW**：独立 Guest Kernel + 被平台授权的硬件 VM 执行后端。
- **A2-SW / QEMU TCG**：独立 Guest Kernel + 实际 CPU 模拟/DBT、SoftMMU、异常/中断和虚拟设备。A2-SW 非 QEMU和 QEMU TCG 是不同实现选项。

## 2. AVF 的使用边界

AOSP AVF reference stack 的重要构件包括 com.android.virt APEX、VirtualizationService、crosvm/VMM、pvmfw、pKVM、Guest kernel/payload、虚拟设备与 Microdroid 工件。产品支持能力取决于 Host OS 构建、设备固件、EL2、内核配置、服务可用性和应用权限。

AVF framework Java APIs（android.system.virtualmachine）属于受限 System API，受 MANAGE_VIRTUAL_MACHINE 权限控制，普通第三方 APK 不应默认假设能直接调用。扫描到 Guest system.img 中含 AVF 用户空间文件，只能得出“发现 AVF 组件候选”，不能推导 Host AVF 已启用、当前应用获得 VM 管理权限、Host pKVM/KVM 可被应用使用、Guest Kernel 获得嵌套虚拟化或 GSI 可原样作为 Microdroid payload/L2 Guest 启动。

UI 必须分开报告 Guest AVF package scan、Host AVF API/service capability、Host VM permission、Guest nested-VM capability。

## 3. 完整 Guest Android 启动工件清单

输入源不同，导入器应扫描并关联（不代表每个包都包含全部文件）：

### ROM/OTA 容器
- OTA ZIP、payload.bin / payload properties、*.new.dat.br；
- sparse image 与 raw image；
- super.img metadata、logical partition descriptors；
- factory archive（tar/tgz 等）、recovery ZIP、厂商固件容器。

### 分区层
- system、system_ext、product、vendor、odm；
- vendor_dlkm、odm_dlkm、system_dlkm（依产品布局）；
- boot、vendor_boot、init_boot、dtbo；
- vbmeta、vbmeta_system、chained vbmeta partitions；
- userdata source/profile（只创建独立实例层，勿将用户原始 userdata 当成安全可写 Guest state）。

### 启动配置
- Kernel Image / GKI，匹配的 kernel config 与模块；
- DTB/DTBO、bootconfig、cmdline；
- first-stage/second-stage init、fstab、ramdisk fragments；
- SELinux policy、VINTF manifest/matrix；
- AVB descriptors、rollback indexes 与签名策略。

仅有 system.img 时，分析结果必须明确标记 SYSTEM_PARTITION_ONLY，不能给出 Ready to boot 状态。

## 4. 镜像解析与转换 Pipeline

~~~text
User file selection (SAF URI)
  -> copy into app-private immutable import store
  -> source SHA-256 / size / container format detection
  -> archive listing and safe extraction (path traversal prevention)
  -> payload/sparse/super metadata parsing
  -> partition inventory and filesystem detection (ext4 / EROFS / raw)
  -> Android build properties / SDK / ABI / fingerprint extraction
  -> AVB metadata and VINTF scan
  -> AVF Guest component scan (APEX, service, binaries, configs)
  -> host capability & backend permission probe
  -> select compatibility profile (exact profile or explicit unsupported)
  -> verify kernel + ramdisk + DTB + vendor + virtual-device contracts
  -> preserve read-only backing partitions
  -> create per-instance CoW userdata / writable state
  -> generate boot plan and diagnostic report
  -> VMM backend prepare -> boot -> lifecycle events -> console
~~~

Robustness requirements:
- Keep original source and partition payloads immutable; record source digest and output digest.
- Verify archive path normalization and symlink handling before extraction.
- Avoid shelling out to ROM-provided scripts as Host commands.
- EROFS is read-only; distinguish filesystem parsing from mounting.
- Sparse expansion and decompression need disk quota, cancellation, progress, and free-space preflight.
- Do not automatically disable AVB or replace vbmeta with an empty image. Report chain and require explicit backend-specific policy.
- CoW must be a per-VM instance layer; no accidental writes into imported image.
- Report each phase and hard blockers as structured diagnostics.

## 5. Guest boot phases and evidence

1. PROFILE_RESOLVED: Host backend and profile selected.
2. ARTIFACTS_VALIDATED: Kernel, DTB, ramdisk, vendor and command line compatibility checked.
3. VMM_CREATED: Guest RAM, vCPU, timer/interrupt and console device initialized.
4. KERNEL_EARLY_BOOT: serial output confirms entry; kernel panic is collected.
5. FIRST_STAGE_INIT: first-stage mount and logical partition resolution.
6. SECOND_STAGE_INIT: properties, SELinux, init rc, service manager.
7. BINDER_READY: Guest Binder driver and servicemanager observable.
8. ZYGOTE_READY: ABI-specific zygote processes start.
9. SYSTEM_SERVER_READY: Android framework core services complete.
10. SURFACEFLINGER_READY: display stack and compositor initialized.
11. ANDROID_READY: UI, input and expected Guest services pass smoke tests.

Console progress must be event-driven by actual backend/logs, not a timer or a button that manually advances stages. UI prototype stage controls are visual scaffolding only.

## 6. Compatibility adaptation profile model

Build profiles around independently versioned compatibility axes, not only androidVersion:

- guestSdk, guestRelease, guestAbi, guestKernelBranch, kernelVersion, bootHeaderVersion;
- hostSdk, hostBuildFingerprint, hostKernelVersion, hostAbi, avfCapability, vmPermission;
- vintfLevel, vendorApiLevel, hidlAidlServices;
- graphics: gralloc mapper HIDL/AIDL versions, minigbm revision, buffer metadata, allocator service, mapper registration, transport mechanism;
- audio, camera, bluetooth, radio, GNSS, health, gatekeeper/keymaster, thermal and vibrator service generations;
- device-model contract: virtio device IDs/features, display resolution/density, input, storage, network;
- exact profile compatibility status: SUPPORTED, EXPERIMENTAL, BLOCKED, UNKNOWN.

A profile is not SUPPORTED until boot evidence, smoke tests, source revisions and payload hashes are checked into test records.

## 7. Provenance and payload integrity

The supplied AndVM A10 gralloc provenance example is a suitable pattern. ZeroVMDroid should retain a JSON record per compatibility payload with:

- Guest SDK/API and ABI target;
- archive SHA-256, per-file SHA-256, source input lock SHA-256;
- upstream source commit IDs and build toolchain/NDK version;
- build recipes, patches, license notices and output manifest;
- ABI contract (e.g. HIDL wire interface version and expected libc++/libhidl ABI);
- allocation authority, FD/buffer transport semantics and required Host/Guest services;
- compatibility profile IDs, probe outputs and test results;
- provenance schema version, signature (where available), build reproducibility status.

Illustrative schema (hashes are placeholders; do not use as real artifact values):

~~~json
{
  "schemaVersion": 1,
  "artifactId": "zvm-guest-api29-gralloc-hidl",
  "guestSdk": 29,
  "guestAbi": "arm64-v8a",
  "archiveSha256": "<computed SHA-256>",
  "sourceInputLockSha256": "<computed SHA-256>",
  "toolchain": { "ndk": "<pinned revision>", "minigbmRevision": "<source commit>" },
  "platformAbi": "API29 HIDL mapper/allocator ABI",
  "files": {
    "lib64/hw/<payload>.so": "<computed SHA-256>"
  },
  "compatibility": {
    "profile": "guest-api29-gralloc-hidl",
    "status": "EXPERIMENTAL",
    "probe": "<probe artifact>",
    "tests": ["mapper registration", "allocation", "metadata roundtrip", "buffer FD transport"]
  },
  "licenses": ["<license identifiers>"]
}
~~~

Runtime install/use policy:
1. select profile only when Guest SDK/ABI and required VINTF services match;
2. verify archive and each payload hash before use;
3. validate ABI and ELF dependencies, symbol versions, linker namespace assumptions;
4. probe service registration and buffer transport;
5. use profile-specific overlay/patch only inside Guest artifact staging area;
6. never patch Host system partition or use Host privilege escalation as a compatibility mechanism;
7. on mismatch, fail closed and present diagnostics rather than silently installing a nearby API generation.

## 8. Graphics / gralloc specifics

A working Android desktop is not equivalent to a successful kernel boot. SurfaceFlinger/Hardware Composer/mapper/allocator, BufferQueue/BLAST, sync fences, display config and rendering backend must agree on buffer layout and metadata.

Gralloc profile tests:
- mapper/allocator interface generation and VINTF registration;
- format/modifier, usage flags, plane layouts, stride/offset and metadata;
- allocation/free and import/export of native handles/FDs;
- buffer lifetime, synchronization fence and producer-consumer handoff;
- Guest display service integration and output surface lifecycle.

Do not equate SCM_RIGHTS with zero-copy. FD passing alone does not supply compatible DMA-BUF, GPU, fence or gralloc semantics. Host and Guest API namespaces are separate contracts.

## 9. UI/UX implementation mapping (Compose Material 3)

Screen flow matching the attached reference recording:
- Home dashboard: VM card/status, CPU/RAM/display summary, start/stop, ROM card, quick actions and boot checklist.
- ROM import: SAF file picker, source format summary, selected image cards, import progress and cancel.
- Compatibility analysis: detected SDK/ABI/partition map, AVB, AVF package scan, kernel/ramdisk match, VINTF/HAL/gralloc profile and explicit blockers.
- VM profile wizard: name, backend, vCPU/RAM, display, storage CoW, network/input/graphics device choices.
- Boot console: dark serial console panel, actual lifecycle stage, progress sourced from backend events, pause/stop/retry, diagnostic logs.
- Guest runtime screen: display surface, input controls, toolbar actions and lifecycle handling.
- Settings: backend policies, limits, logging, ADB/Shizuku authorization, file sharing, network, appearance, licenses.
- Error/recovery: stage-specific error, reason, evidence/log excerpt, retry with alternate supported profile, export diagnostic bundle.

Compose requirements:
- Material 3 theme tokens and responsive edge-to-edge layout;
- ViewModel + StateFlow screen state, immutable UI models and lifecycle-aware collection;
- Navigation Compose and nested wizard destinations;
- repository/use-case layer for import/analyze/profile/lifecycle; no engine logic inside Composables;
- stateful dialogs/sheets for backend choice, profile edit and error details;
- SAF URI persisted only when permission supports it; source copied to app-private store;
- accessibility labels, semantics, scalable typography, dark theme;
- boot state event-driven and survives configuration change;
- real host capability and ROM analyzer results; never demo hard-coded compatibility statuses.

## 10. Upstream comparison and references

- AOSP AVF overview/architecture: https://source.android.com/docs/core/virtualization
- AVF getting started: https://android.googlesource.com/platform/packages/modules/Virtualization/+/main/docs/getting_started.md
- AVF API permissions: https://android.googlesource.com/platform/packages/modules/Virtualization/+/HEAD/libs/framework-virtualization/README.md
- GSI concepts: https://source.android.com/docs/core/tests/vts/gsi
- AEmulator public project: https://github.com/uxazu/aemulator
- ZeroVMDroid gralloc analysis: ../merged_android.hardware.graphics.mapper@3.0-impl.minigbm.so_report.md

AEmulator describes an ARM64 native engine for newer Android/GSI guests and QEMU for older 32-bit firmware, with Binder fixes, read-only Guest system partition, graphics/audio paths. This is evidence of compatibility work breadth, not a drop-in implementation or license clearance.

## 11. Acceptance criteria

A profile may move from EXPERIMENTAL to SUPPORTED only when:
- source and payload hashes/provenance are present;
- import and partition map parse tests pass;
- Host backend availability and permission are verified;
- matching kernel/DTB/ramdisk/vendor/bootconfig artifacts are recorded;
- Guest reaches kernel, init, Binder, zygote, system_server and SurfaceFlinger milestones;
- cold boot, reboot, stop/start, userdata persistence and CoW isolation tests pass;
- graphics, input, storage, network and essential HAL smoke tests pass for declared feature set;
- crash/panic/boot-loop diagnostics are reproducible and documented;
- matrix identifies Host model/OS build, Guest image build, backend and resource configuration.

UI prototype, successful image extraction, or presence of AVF files inside a GSI is not sufficient evidence of full Android Guest support.
