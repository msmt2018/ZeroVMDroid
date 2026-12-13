# ZeroDroid 源码地图与模块职责索引

> 本文分开记录“当前仓库已有文件”和“计划创建的模块”。计划路径不是现有源码证明。
> 目标仓库：msmt2018/ZeroVMDroid

## 1. 当前实际源码地图（main）

```text
ZeroVMDroid/
├── .github/
│   └── workflows/
│       └── import-upstream-sources.yml
├── README.md
├── app/
│   └── src/main/java/com/zerovmdroid/ui/
│       └── ZeroVMDroidApp.kt
├── docs/
│   ├── architecture/
│   │   ├── dual-engine-implementation-blueprint.md
│   │   ├── gsi-guest-boot-and-rom-adaptation-guide.md
│   │   └── non-root-runtime-backends.md
│   └── merged_android.hardware.graphics.mapper@3.0-impl.minigbm.so_report.md
├── sources/
│   └── upstream-repositories.tsv
└── third_party/
    └── upstream/
        └── [部分上游仓库已导入，完整性需逐仓库核验]
```

### 当前状态说明

- App 当前可见 Kotlin 源码入口只有一个 Compose UI 文件；不能推断完整导航、VM 管理、ROM 导入和 native runtime 已实现。
- 本次读取到的仓库顶层清单未显示完整 Gradle/CMake/Rust 工程配置；工程基线需先盘点/补齐。
- 已有三份架构文档是设计基线，不是功能完成证明。
- `sources/upstream-repositories.tsv` 当前 69 条仓库记录。
- `third_party/upstream` 存在若干仓库目录；必须进一步核对文件数、子模块内容、LFS pointer、许可证和 commit。
- 当前 workflow 的矩阵 Job 改造已经提交，但需要真实 Actions Run 验证。

## 2. 目标源码地图

目标模块划分如下；只有实现、构建、测试并更新状态后才可标为完成。

```text
app/
  src/main/java/com/zerovmdroid/
    ZeroDroidApplication.kt
    MainActivity.kt
    navigation/
    ui/
      design/
      dashboard/
      rom/
      firmware/
      vm/
      console/
      settings/
      diagnostics/
    platform/
      document/
      surface/
      notification/
      lifecycle/

core/
  common/
  model/
  storage/
  jobs/
  capability/
  image-api/
  rom-analyzer/
  guest-profile/
  backend-api/
  vm-orchestrator/
  rom-library/
  diagnostics/
  security/
  settings/
  shizuku-bridge/

native/
  CMakeLists.txt
  include/zerodroid/
    backend/
    guest/
    device/
    common/
  common/
  image/
    probe/
    archive/
    sparse/
    payload/
    super/
    filesystem/
    partition/
  boot/
  avb/
  vintf/
  runtime/
  backend/
    container/
    native-vmm/
    avf/
  cpu/
  memory/
  interrupt/
  device-bus/
  virtio/
    transport/
    block/
    console/
    net/
    input/
    gpu/
  storage/
  display/
  audio/
  network/
  jni/
  rust/
    image-core/
    manifest-core/
    cow-store/
    fuzz-support/

guest/
  profiles/
  kernels/
  dtb/
  ramdisks/
  device-manifests/
  fixtures/

tools/
  host-cli/
  image-inspector/
  profile-validator/
  test-fixtures/

test/
  unit/
  integration/
  native/
  guest/
  fuzz/
  performance/

sources/
  upstream-repositories.tsv
  source-lock.json
  import-status.json

third_party/
  upstream/
  patches/
  build/
  licenses/

docs/
  architecture/
  development/
  modules/
  protocols/
  testing/
  release/
```

## 3. Kotlin 模块源码地图

| 模块 | 主要包/目录 | 关键类型（计划） | 职责 |
|---|---|---|---|
| app | com.zerovmdroid.ui | AppNavHost、DashboardScreen、RomImportScreen、VmScreen | UI 与导航 |
| core:common | com.zerovmdroid.core.common | AppResult、ErrorCode、AppLogger、EventEnvelope | 公共基础 |
| core:model | com.zerovmdroid.core.model | RomArtifact、PartitionRecord、BootBundle、GuestProfile、VmInstance | 稳定数据模型 |
| core:storage | com.zerovmdroid.core.storage | ArtifactStore、WorkspaceManager、RomDao | 文件和元数据存储 |
| core:jobs | com.zerovmdroid.core.jobs | ImportJob、JobState、ProgressEvent | 长任务生命周期 |
| core:capability | com.zerovmdroid.core.capability | HostCapabilityProbe、BackendCapability | 宿主能力探测 |
| core:image-api | com.zerovmdroid.core.image | ImageInspector、ImageNativeBridge | 镜像 native facade |
| core:rom-analyzer | com.zerovmdroid.core.analyzer | RomAnalyzer、CompatibilityReport | ROM 汇总分析 |
| core:guest-profile | com.zerovmdroid.core.guest | GuestProfileBuilder、BootArtifactSet | Guest 工件组合 |
| core:backend-api | com.zerovmdroid.core.backend | GuestBackend、BackendEvent、BackendDescriptor | 后端统一接口 |
| core:vm-orchestrator | com.zerovmdroid.core.vm | VmOrchestrator、VmStateMachine | VM 管理 |
| core:diagnostics | com.zerovmdroid.core.diagnostics | BootTrace、RuntimeMetrics、CrashReport | 诊断 |
| core:security | com.zerovmdroid.core.security | ImportPolicy、CapabilityPolicy、AuditRecord | 权限和审计 |
| core:settings | com.zerovmdroid.core.settings | AppSettings、VmSettings、DeviceProfileSettings | 分层配置 |

## 4. Native 模块源码地图

| 模块 | 语言 | 关键源文件/类型（计划） | 输入 → 输出 |
|---|---|---|---|
| native/common | C++ | status.h、logging.h、fd_raii.h | 错误、日志、资源管理 |
| native/image/probe | Rust/C++ | format_probe.rs | bytes → FormatDescriptor |
| native/image/sparse | C++/Rust | sparse_reader.* | sparse → raw stream |
| native/image/payload | Rust | payload_reader.rs | payload.bin → partition streams |
| native/image/super | C++/Rust | lp_metadata_reader.* | super metadata → PartitionGraph |
| native/image/filesystem | C++/Rust | fs_probe.* | image → filesystem metadata |
| native/boot | C++ | boot_image_reader.*、dtb_reader.* | boot artifacts → BootBundle |
| native/avb | C++ | avb_inspector.* | vbmeta → AvbReport |
| native/vintf | C++ | vintf_inspector.* | XML → VintfReport |
| native/runtime | C++ | runtime_context.*、event_queue.* | runtime lifecycle |
| native/backend/native-vmm | C++/Rust | native_vmm.* | GuestProfile → Guest execution |
| native/backend/avf | Kotlin/C++ | avf_adapter.* | supported AVF API → backend handle |
| native/backend/container | C++ | container_supervisor.* | A1 profile → process runtime |
| native/cpu | C++/Rust | guest_cpu.*、decoder.* | Guest instruction → execution |
| native/memory | C++ | guest_memory.*、address_space.* | Guest RAM/map |
| native/interrupt | C++ | irq_controller.*、virtual_timer.* | IRQ/timer events |
| native/device-bus | C++ | device_bus.* | device registration/routing |
| native/virtio/transport | C++ | virtio_transport.*、virtqueue.* | virtio protocol |
| native/virtio/block | C++ | virtio_block.* | block request → backing/CoW |
| native/storage | Rust/C++ | cow_store.rs | writes → per-VM overlay |
| native/virtio/console | C++ | virtio_console.* | guest console → log stream |
| native/network | C++/Rust | virtio_net.*、host_network_bridge.* | guest packets ↔ host bridge |
| native/display | C++ | scanout.*、surface_bridge.* | framebuffer → Android Surface |
| native/input | C++ | input_device.* | touch/key → guest events |
| native/audio | C++ | audio_device.* | guest PCM ↔ Android audio |
| native/jni | C++ | native_bridge.cpp | Kotlin ↔ stable C ABI |

CPU 模拟器是 A2 的核心研发项，不能用 Binder proxy、Hook 或 Socket RPC 代替。若没有 AVF/KVM 授权硬件执行后端，必须提供完整软件执行后端（Guest ISA、MMU、异常/中断、定时器、设备模型）。生产核心不依赖 QEMU/AEMU。

## 5. Guest 工件地图

```text
guest/
├── profiles/
│   ├── arm64-virt-minimal.json
│   └── android-arm64-gsi.json
├── kernels/
│   └── <kernel-branch>/<build-id>/
│       ├── Image
│       ├── modules/
│       ├── kernel.config
│       └── build-manifest.json
├── dtb/
├── ramdisks/
├── device-manifests/
└── fixtures/
    ├── minimal-linux/
    ├── android-boot/
    └── image-parser/
```

Guest 工件需记录来源、版本、SHA-256、构建参数、Kernel config、模块 ABI、设备 profile 和许可证。不能把厂商手机 Kernel 随意作为通用虚拟机 Kernel。

## 6. 69 个上游仓库的用途索引

| 分组 | manifest key |
|---|---|
| AOSP manifest / 设备参考 | aosp-manifest、cuttlefish、goldfish-device、goldfish-kernel |
| Android system / image tools | android-system-core、android-system-extras、mkbootimg、adb、android-update-engine |
| AVB / SELinux / VINTF | avb、sepolicy、libvintf |
| Kernel / GKI | android-common-kernel、kernel-superproject、kernel-manifest、kernel-configs、linux-upstream |
| AVF / VMM 参考 | android-virtualization-framework、crosvm |
| Guest Kernel modules | kernel-virtual-device、kernel-virtio-msg、kernel-binder |
| Graphics / GPU | gfxstream、virglrenderer、mesa、swiftshader、vulkan-headers、vulkan-loader、angle、libdrm |
| OTA / filesystem | payload-dumper-go、erofs-utils、e2fsprogs、f2fs-tools、brotli |
| Compression / archive | lz4、zstd、xz、libarchive、zlib、libziparchive |
| Protocol / serialization | protobuf、virtio-spec |
| Device tree | dtc、libufdt |
| Host libraries / security | libusb、libxml2、openssl、android-logging、libprocinfo、libdmabufheap |
| Boot research | magisk |

每个上游仓库都应通过 `sources/source-lock.json` 记录 commit、子模块 commit、LFS 完整性、许可证、用途、构建目标和集成状态。Cuttlefish/Goldfish/QEMU 类参考不能被误标成 ZeroDroid 生产执行引擎。

## 7. 关键接口与数据契约

### 7.1 GuestProfile（概念字段）

- schemaVersion
- profileId / displayName
- guestArchitecture
- kernelArtifact / dtbArtifact / ramdiskArtifact
- partitions[]：name、artifactId、filesystem、readOnly、slot
- boot：cmdline、bootconfig、initrd layout
- machine：cpuCount、memoryBytes、interruptModel、timerModel、deviceModel
- devices：block、console、network、display、input、audio
- storage：userdata、cowBackend、quota
- backendPreference / requiredCapabilities
- securityPolicy / diagnosticsPolicy

### 7.2 ErrorCode 分类

- IMPORT_*：权限、读取、格式、空间、校验
- IMAGE_*：sparse、payload、super、filesystem、boot、AVB
- COMPAT_*：ABI、Kernel、VINTF、HAL、设备模型
- CAPABILITY_*：AVF/KVM、权限、内存、设备节点
- BACKEND_*：初始化、执行、设备、资源
- GUEST_BOOT_*：kernel、init、mount、SELinux、Binder、system_server
- STORAGE_*：CoW、I/O、配额、损坏
- SECURITY_*：路径逃逸、未授权访问、输入不可信
错误必须携带阶段、模块、可诊断上下文，不返回仅有“Unknown error”。

## 8. 目录/模块状态字段

建议在 `docs/modules/module-status.md` 维护以下状态：
- PLANNED：只有设计。
- SCAFFOLDED：目录/构建 target 已建立。
- IMPLEMENTING：存在实质代码。
- UNIT_TESTED：单元测试通过。
- INTEGRATED：真实调用方集成通过。
- DEVICE_VERIFIED：目标 Android 设备实测。
- RELEASED：发布产物和文档齐全。

不得以“目录存在”或“源码下载完成”标记 INTEGRATED。

## 9. 开发顺序

1. 工程/构建/CI 基线。
2. common/model/storage/jobs/capability。
3. native image parser + ROM Analyzer。
4. Compose ROM/Firmware Import UI。
5. Guest Profile + Kernel/GKI 构建和工件管理。
6. Backend ABI + console + memory/CPU/interrupt/device bus。
7. virtio-blk + CoW + minimal Guest boot。
8. Android init/Binder/SELinux/system_server。
9. display/input/network。
10. audio/GPU/advanced devices。
11. VM lifecycle/settings/diagnostics/snapshot/multi-instance。
12. A1 容器兼容模式和独立验证。
13. 发布、SBOM、兼容矩阵和长稳测试。

## 10. 关联文档

- 主计划：`docs/development/MASTER_DEVELOPMENT_PLAN.md`
- 本源码地图：`docs/development/SOURCE_CODE_MAP.md`
- 双引擎接口蓝图：`docs/architecture/dual-engine-implementation-blueprint.md`
- GSI 启动适配：`docs/architecture/gsi-guest-boot-and-rom-adaptation-guide.md`
- 免 Root 运行时边界：`docs/architecture/non-root-runtime-backends.md`
- 上游清单：`sources/upstream-repositories.tsv`
- 导入工作流：`.github/workflows/import-upstream-sources.yml`


## ROM/Guest 分区处理详细手册

- `docs/architecture/rom-partition-virtualization-handbook.md`：ROM 容器、全分区用途、文件系统、boot/DTB/AVB、VINTF/HAL、虚拟硬件、Guest Boot Bundle、版本差异和分阶段验收。


## Guest Display 与 Session Activity 规划

- `docs/architecture/guest-display-runtime-session-activity-plan.md`：Guest 启动状态机、Android 图形栈、SurfaceView/Native Renderer、VirtIO 显示设备、帧传输/Fence、输入坐标映射、截图/录像/画面转发、VM 状态快照、Compose Material 3 UI 线框、Kotlin/Native 目标源码地图和 D0–D7 验收计划。
- 当前状态：PLANNED。该文档是架构和实施规划，不代表 Display Device、Renderer、Session Service 或 Guest Android 图形栈已经实现。
- 建议模块：`core:graphics`、`core:capture`、`native:display`、`test:graphics`、`test:display`、`test:capture`。新增前先核对 Gradle settings 和现有模块，避免重复模块。
- 关联主计划：先完成 Guest Kernel/VMM 和基础虚拟设备，再按 D0→D7 顺序实现显示链；GPU 加速和 Runtime Snapshot 不作为第一阶段前置条件。


## ANGLE 图形引擎集成

- `docs/architecture/angle-graphics-backend-integration-plan.md`：ANGLE Host/Guest/Remote GLES 三种部署位置、Host EGL/GLES Renderer、Guest↔Host Graphics Transport、虚拟 GPU 命令协议、SurfaceView、Fence、实时帧同步、截图/录像/转发、GN/Ninja 构建、许可证与安全隔离、A0–A9 实施验收。
- ANGLE 上游已在 `sources/upstream-repositories.tsv` 中登记；不重复添加。仍需核验 commit、DEPS 闭包和实际构建状态。
- ANGLE 是 GLES/EGL 转换/执行层，不替代 VMM、Guest Kernel 驱动、VirtIO 显示设备、帧传输协议或 Capture Engine。
- 建议模块：`core:graphics-api`、`core:graphics-angle`、`core:graphics-transport`、`native/graphics/angle`、`native/graphics/transport`。新增前检查现有模块和 CMake/Gradle 结构。


## DroidVM 上游源码研究

- 研究说明：docs/research/DROIDVM_RESEARCH_NOTES.md。
- 固定源码：third_party/upstream/DroidVM-master/，由 .github/workflows/import-droidvm-research.yml 克隆上游主仓库、递归 submodule 并物化 Git LFS。
- 固定 revision：5412389651e3077bbac2614c1f8ab269d2d97c4a。
- 导入清单：sources/research-repositories.tsv。
- 子模块 commit 清单：导入目录中的 UPSTREAM_SUBMODULES.txt。
- 导入成功前，目标源码目录不能标记为已下载；工作流成功后仍只能标记为 RESEARCH_IMPORTED，不能标记为 ZeroDroid 已集成。
- 研究重点：Gunyah、GenieZone、KVM、daemon 权限边界、VMM/VirtIO、磁盘 COW、网络、显示/输入、Guest-host 文件共享。
- 上游同时包含 crosvm 与 QEMU 路线；ZeroDroid 生产核心不引入 QEMU。任何上游代码复用均需独立许可证审查和架构评审。
