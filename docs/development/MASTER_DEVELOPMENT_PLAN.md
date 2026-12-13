# ZeroDroid 全模块开发计划与架构基线

> 文档类型：主开发计划（Master Development Plan）
> 状态：规划基线；除明确标记为“现有”的文件外，目录和模块均为拟建结构，不代表代码已经实现。
> 目标仓库：msmt2018/ZeroVMDroid
> 工具链基线：JDK 25、Android NDK r29、compileSdk 37；Gradle/AGP/Kotlin/Compose 版本在构建基线阶段锁定并写入 Version Catalog。
> 产品目标：Android 手机上的 ROM/GSI 导入、解析、虚拟设备配置与隔离运行平台。

## 0. 当前仓库现状与规划约束

本次规划以 main 分支实际结构为依据：

- 当前 Android 源码入口只有 `app/src/main/java/com/zerovmdroid/ui/ZeroVMDroidApp.kt`。
- 已有架构文档：`docs/architecture/dual-engine-implementation-blueprint.md`、`non-root-runtime-backends.md`、`gsi-guest-boot-and-rom-adaptation-guide.md`。
- 已有图形分析报告：`docs/merged_android.hardware.graphics.mapper@3.0-impl.minigbm.so_report.md`。
- 上游清单：`sources/upstream-repositories.tsv`，本次更新后为 73 个仓库（以清单实际行数为准）。
- 上游源码已存在部分导入目录；不能仅凭目录存在就认定每个仓库完整、可构建或已集成。
- `.github/workflows/import-upstream-sources.yml` 使用动态矩阵，每个变更的 manifest 条目独立 Job，最大并发 10；普通 push 只导入相对父提交发生变化的条目，手动触发则导入完整清单。Job 内完成克隆、固定 revision checkout、递归 submodule / Git LFS materialization、快照提交与临时目录清理。仍需以 Actions 实际运行结果验证导入成功。

### 0.1 必须遵守的产品边界

1. ZeroDroid 的核心是自研 Android 虚拟化运行时、Guest Kernel 集成、虚拟设备和 ROM pipeline，不是 QEMU/AEMU 的 UI 包装。
2. QEMU、AEMU、Cuttlefish、Goldfish 可用于协议、设备模型、启动参数、测试参考和结果对照；不得把它们描述为 ZeroDroid 自研核心。生产路线不得暗中依赖 QEMU/AEMU。
3. 必须区分 A1 共享宿主内核的用户态兼容容器、A2 独立 Guest Kernel Runtime，以及设备真实支持时的 AVF/KVM 加速后端。A1 不是完整 VM。
4. AVF APEX 在 ROM 中存在，不等于 pKVM/EL2 已可用，也不等于 L1 Guest 能创建 L2。必须静态扫描、运行时探测和真实启动测试分开报告。
5. 普通 APK/ADB Shell/Shizuku 不自动拥有 Root、/dev/kvm、EL2、内核模块、任意 mount namespace 或系统签名权限。能力探测必须以实际权限和系统接口为准，不通过漏洞提权或隐蔽绕过宿主安全边界。
6. GSI system.img 不是完整 VM 工件。完整启动需要匹配的 Guest Kernel、DTB、ramdisk、vendor/HAL、动态分区、启动参数、虚拟设备和 Guest Binder。
7. 不能把“源码已下载”“JNI 可加载”“内核编译成功”或“应用 UI 可操作”当作 Android Guest 已启动。

## 1. 产品目标与交付层级

### L0：工程基础可用
- Gradle 工程可复现构建；Kotlin、Compose、NDK、CMake、Rust toolchain 固定。
- 统一日志、错误码、任务取消、能力报告、配置 schema 和测试框架。
- 所有第三方源码有版本、commit、许可证、补丁和构建状态记录。

### L1：ROM 分析器可用
- 导入 ZIP、payload.bin、sparse/raw、super.img、boot/vendor_boot/init_boot、vbmeta、ext4、EROFS、F2FS 等。
- 生成分区清单、Android 版本/ABI、AVB、VINTF、Kernel、AVF 组件和兼容性报告。
- 不要求启动 VM。

### L2：用户态兼容运行时 A1
- 运行项目自有的 ARM64 用户态测试程序和明确适配的 Guest 用户态组件。
- 实现私有 rootfs 文件视图、ELF 依赖分析、进程管理、RPC、FD 传递和日志。
- 清楚标记共享宿主内核，不能宣传为完整 GSI VM。

### L3：独立 Guest Kernel Runtime A2
- 自研/集成非 QEMU 的 VMM 执行核心，具备 Guest CPU 执行、Guest RAM、地址转换、异常/中断、定时器和虚拟设备。
- 先启动自控的最小 ARM64 Linux Guest，再启动匹配的 Android GKI/Guest Kernel。
- Guest 内核具备 Binder、virtio、块设备和所需文件系统驱动。

### L4：Android Guest 启动
- 形成 Kernel + DTB + ramdisk + system/vendor/product + vbmeta + 虚拟设备 profile 的可复现组合。
- Guest init、分区挂载、SELinux、property service、servicemanager、zygote、system_server、SurfaceFlinger 按序推进。
- 提供串口日志和启动阶段诊断。

### L5：交互式 VM 产品
- 图形、输入、网络、音频、剪贴板、文件共享、快照、暂停/恢复、资源限制和多实例。
- Compose UI 完整管理 ROM、固件、VM、运行状态和分层设置。

## 2. 总体架构

```text
┌────────────────────────────────────────────────────────────────────┐
│ Android App / Jetpack Compose Material 3                            │
│ Dashboard · ROM Library · Import Wizard · VM Wizard · Console       │
│ VM Detail · Device Settings · Runtime Settings · Diagnostics        │
└───────────────────────────────┬────────────────────────────────────┘
                                │ Use Cases / StateFlow
┌───────────────────────────────▼────────────────────────────────────┐
│ Application & Domain Layer (Kotlin)                                 │
│ VM Orchestrator · ROM Catalog · Profile · Job Queue · Event Bus      │
│ Capability Policy · Permission Broker · Storage Repository          │
└──────────────┬─────────────────────────────┬────────────────────────┘
               │                             │
┌──────────────▼──────────────┐  ┌───────────▼────────────────────────┐
│ ROM / Firmware Pipeline     │  │ Host Capability & AVF Inspector    │
│ Probe · Extract · Parse     │  │ ABI · Kernel · AVF · KVM · RAM      │
│ Partition · AVB · VINTF     │  │ SELinux · API · Device permission   │
│ FS · Manifest · CoW         │  │ GPU · Storage · Thermal             │
└──────────────┬──────────────┘  └───────────┬────────────────────────┘
               └──────────────┬──────────────┘
                              ▼
┌────────────────────────────────────────────────────────────────────┐
│ Backend API / Runtime Router                                        │
│ A1 Container · A2 Native Guest Runtime · AVF Adapter (when allowed) │
└───────────────────────────────┬────────────────────────────────────┘
                                ▼
┌────────────────────────────────────────────────────────────────────┐
│ Native Runtime (C/C++ + Rust)                                       │
│ Guest CPU · Memory · MMU · Interrupt · Timer · Boot · Device Bus     │
│ VirtIO · Block CoW · Console · Network · Display · Input · Audio    │
│ Guest Kernel Loader · Snapshot · Metrics · Crash Recovery           │
└───────────────────────────────┬────────────────────────────────────┘
                                ▼
┌────────────────────────────────────────────────────────────────────┐
│ Guest Android                                                       │
│ Guest Kernel/GKI · Binder · init · SELinux · VINTF · HAL             │
│ system · system_ext · product · vendor · userdata                   │
└────────────────────────────────────────────────────────────────────┘
```

### 2.1 核心数据流

```text
Document/File Picker
 → ImportJob
 → Immutable Source Artifact + SHA-256
 → Format Probe
 → Safe Extraction Workspace
 → Partition Graph
 → Android/Kernel/AVF/VINTF Analysis
 → Compatibility Report
 → Guest Profile Builder
 → Backend Capability Match
 → VM Instance + Read-only Base Images + CoW Writable Disks
 → Guest Boot
 → Runtime Events / Console / Metrics
```

## 3. 模块总表

| 编号 | 模块 | 主要技术 | 主要职责 | 优先级 |
|---|---|---|---|---|
| M00 | build-logic | Gradle Kotlin DSL、Version Catalog | 工程构建、依赖锁定、质量门禁 | P0 |
| M01 | app | Kotlin、Compose Material 3 | 导航、页面、交互、主题、窗口适配 | P0 |
| M02 | core:common | Kotlin | Result、错误码、日志、ID、时间、事件 | P0 |
| M03 | core:model | Kotlin、kotlinx.serialization | ROM、Partition、GuestProfile、VM 状态 schema | P0 |
| M04 | core:storage | Kotlin、SAF、Room | URI、私有存储、数据库、配额和缓存 | P0 |
| M05 | core:jobs | Kotlin Coroutines/Flow | 导入任务、取消、进度、重试、恢复 | P0 |
| M06 | core:capability | Kotlin + JNI probe | Host ABI、内核、AVF/KVM、权限、资源探测 | P0 |
| M07 | core:image-api | Kotlin/JNI | 镜像解析统一 API | P0 |
| M08 | native:image | Rust/C++ | 格式探测、payload、sparse、super、分区、文件系统 | P0 |
| M09 | native:boot | C/C++、Rust | boot image、DTB、ramdisk、bootconfig、cmdline | P1 |
| M10 | native:avb | C/C++ | AVB metadata、descriptor、链路验证与报告 | P1 |
| M11 | native:vintf | C++/Rust | VINTF manifest/matrix 解析和匹配报告 | P1 |
| M12 | core:rom-analyzer | Kotlin | 汇总镜像、Kernel、AVF、VINTF 分析结果 | P0 |
| M13 | core:guest-profile | Kotlin | Guest 工件组合、设备 profile、启动参数 schema | P1 |
| M14 | core:backend-api | Kotlin + C ABI | 统一后端接口、ABI 版本、事件、错误传递 | P0 |
| M15 | native:runtime-common | C++/Rust | 生命周期、资源管理、事件队列、日志 | P1 |
| M16 | native:backend-container | C/C++ | A1 共享内核用户态兼容运行时 | P2 |
| M17 | native:backend-native-vmm | C/C++/Rust | A2 非 QEMU 独立 Guest 执行核心 | P1，最高难度 |
| M18 | native:backend-avf | Kotlin/C++ adapter | 受支持 AVF 接口适配，不接管系统私有权限 | P1 |
| M19 | native:guest-cpu | C/C++/Rust | Guest ISA 执行/翻译/寄存器状态 | P1 |
| M20 | native:guest-memory | C/C++ | Guest RAM、地址空间、MMU/SoftMMU、映射 | P1 |
| M21 | native:interrupt-timer | C/C++ | IRQ、虚拟定时器、时钟和唤醒 | P1 |
| M22 | native:device-bus | C/C++ | 虚拟总线、设备注册、资源和中断路由 | P1 |
| M23 | native:virtio | C/C++/Rust | virtio transport、队列、feature negotiation | P1 |
| M24 | native:virtio-block | C/C++ | system/vendor/userdata 块设备 | P1 |
| M25 | native:cow-storage | Rust/C++ | 只读 backing + per-VM 写层、快照 | P1 |
| M26 | native:console | C/C++ | UART/virtio-console、日志、调试控制台 | P1 |
| M27 | native:network | C/C++/Rust | virtio-net、NAT/代理、DNS、端口映射 | P2 |
| M28 | native:display | C/C++ | framebuffer/scanout、Surface 输出 | P2 |
| M29 | native:gpu | C/C++ | 虚拟 GPU/图形协议桥接，后续阶段 | P3 |
| M30 | native:input | Kotlin/C++ | 触摸、键盘、鼠标、旋转和输入注入 | P2 |
| M31 | native:audio | C/C++ | 虚拟音频设备、宿主 AudioTrack/AAudio bridge | P3 |
| M32 | native:vsock-ipc | C/C++/Kotlin | Guest-host 控制通道和服务发现 | P2 |
| M33 | core:vm-orchestrator | Kotlin | 创建、启动、暂停、恢复、停止、销毁、状态机 | P1 |
| M34 | core:rom-library | Kotlin/Room | ROM/固件仓库、元数据、重复检测 | P1 |
| M35 | core:diagnostics | Kotlin + native | 日志、崩溃、启动阶段、性能、导出报告 | P1 |
| M36 | core:security | Kotlin/Rust | 输入校验、权限策略、沙箱、审计、密钥管理 | P0 |
| M37 | core:settings | Kotlin/DataStore | 全局/VM/设备/运行时分层配置 | P2 |
| M38 | core:shizuku-bridge | Kotlin | 可选用户授权 Shell 操作，严格能力探测 | P2 |
| M39 | test:unit | Kotlin/Rust/C++ | 单元测试、模糊测试、格式样本 | P0 |
| M40 | test:integration | Android/JNI | SAF、JNI、存储、后端接口集成 | P1 |
| M41 | test:guest | Guest fixtures | Kernel boot、init、Binder、服务启动测试 | P1 |
| M42 | test:performance | Macrobenchmark/native benchmark | CPU、内存、I/O、启动和图形性能 | P2 |
| M43 | tools:cli | Rust/C++ | 主机端镜像检查、profile 校验和回归工具 | P1 |
| M44 | docs | Markdown/Mermaid | 架构、源码地图、接口、测试和发布说明 | P0 |

### 3.1 模块依赖规则

- UI 只能依赖 Application/Domain API，不允许直接调用 JNI 或 native struct。
- Domain 不依赖 Android UI；Android framework API 放在 data/platform adapter。
- ROM Analyzer 只消费 Image API 和分析器，不直接操作 VM 后端。
- Guest Profile 是 VM 后端唯一配置输入，必须有 schema version 和迁移机制。
- Kotlin ↔ native 通过稳定 C ABI/JNI façade；不将 C++ 类布局直接暴露给 Kotlin。
- native 公共 API 必须有 ABI version、错误码、线程/回调约定和生命周期规则。
- 后端不得直接访问 Compose/View；Surface、输入和日志由接口注入。
- third_party 上游源码不直接散落进 app；通过明确的 build target 和 adapter 集成。

## 4. 建议最终源码目录地图

以下是目标目录，不是当前已全部存在的目录：

```text
ZeroVMDroid/
├── app/
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── java/com/zerovmdroid/
│       │   ├── ZeroDroidApplication.kt
│       │   ├── MainActivity.kt
│       │   ├── navigation/
│       │   ├── ui/
│       │   │   ├── design/
│       │   │   ├── dashboard/
│       │   │   ├── rom/
│       │   │   ├── firmware/
│       │   │   ├── vm/
│       │   │   ├── console/
│       │   │   ├── settings/
│       │   │   └── diagnostics/
│       │   └── platform/
│       └── res/
├── core/
│   ├── common/
│   ├── model/
│   ├── storage/
│   ├── jobs/
│   ├── capability/
│   ├── image-api/
│   ├── rom-analyzer/
│   ├── guest-profile/
│   ├── backend-api/
│   ├── vm-orchestrator/
│   ├── rom-library/
│   ├── diagnostics/
│   ├── security/
│   ├── settings/
│   └── shizuku-bridge/
├── native/
│   ├── CMakeLists.txt
│   ├── rust/
│   │   ├── image-core/
│   │   ├── manifest-core/
│   │   ├── cow-store/
│   │   └── fuzz-support/
│   ├── include/zerodroid/
│   │   ├── backend/
│   │   ├── guest/
│   │   ├── device/
│   │   └── common/
│   ├── common/
│   ├── image/
│   │   ├── probe/
│   │   ├── archive/
│   │   ├── sparse/
│   │   ├── payload/
│   │   ├── super/
│   │   ├── filesystem/
│   │   └── partition/
│   ├── boot/
│   ├── avb/
│   ├── vintf/
│   ├── runtime/
│   ├── backend/
│   │   ├── container/
│   │   ├── native-vmm/
│   │   └── avf/
│   ├── cpu/
│   ├── memory/
│   ├── interrupt/
│   ├── device-bus/
│   ├── virtio/
│   │   ├── transport/
│   │   ├── block/
│   │   ├── console/
│   │   ├── net/
│   │   ├── input/
│   │   └── gpu/
│   ├── storage/
│   ├── display/
│   ├── audio/
│   ├── network/
│   └── jni/
├── guest/
│   ├── profiles/
│   ├── kernels/
│   ├── dtb/
│   ├── ramdisks/
│   ├── device-manifests/
│   └── fixtures/
├── tools/
│   ├── host-cli/
│   ├── image-inspector/
│   ├── profile-validator/
│   └── test-fixtures/
├── test/
│   ├── unit/
│   ├── integration/
│   ├── native/
│   ├── guest/
│   ├── fuzz/
│   └── performance/
├── sources/
│   ├── upstream-repositories.tsv
│   ├── source-lock.json
│   └── import-status.json
├── third_party/
│   ├── upstream/
│   ├── patches/
│   ├── build/
│   └── licenses/
├── docs/
│   ├── architecture/
│   ├── development/
│   ├── modules/
│   ├── protocols/
│   ├── testing/
│   └── release/
├── gradle/
│   └── libs.versions.toml
├── build.gradle.kts
├── settings.gradle.kts
├── gradle.properties
└── CMakePresets.json
```

## 5. Android App 页面与交互范围

所有页面使用 Jetpack Compose + Material 3。页面状态由 ViewModel/StateFlow 驱动；长任务由 WorkManager 或应用内任务协调器管理，避免在 UI coroutine 中执行长时间解包/克隆/镜像扫描。

### 5.1 主导航

- Dashboard：虚拟机运行摘要、最近 ROM、资源使用、最近任务和诊断入口。
- ROM Library：ROM/GSI/OTA/镜像列表、搜索、过滤、版本/ABI/状态标签。
- Firmware：boot、vendor_boot、init_boot、dtbo、vbmeta、vendor、firmware 工件库。
- Virtual Machines：VM 列表、创建、启动、暂停、恢复、停止、删除。
- Tools：镜像分析、分区查看器、启动工件检查、能力探测。
- Settings：全局设置、存储、权限、默认设备 profile、日志和实验开关。

### 5.2 ROM 导入向导

1. 选择文件/目录：SAF URI，支持 ZIP、GSI、IMG、payload.bin、super.img 等。
2. 来源与完整性：文件名、大小、SHA-256、来源备注；不默认信任未知来源。
3. 格式识别：自动识别容器、稀疏格式、分区镜像、OTA。
4. 解包计划：预估空间、展开大小、分区数量、风险和冲突。
5. 执行任务：分阶段进度、取消、暂停（仅可暂停步骤）、错误明细。
6. 解析报告：Android 版本、ABI、分区、Kernel、AVB、VINTF、AVF。
7. 兼容性评估：匹配设备 profile、Guest Kernel 和后端，明确显示阻断原因。
8. 保存 ROM Profile：原始工件只读，派生文件有来源关系和哈希。

### 5.3 固件/分区导入

- Boot Image：kernel、ramdisk、header version、cmdline、bootconfig。
- Vendor Boot：ramdisk fragments、modules、dtb。
- Init Boot：generic ramdisk。
- DTB/DTBO：设备树和 overlay。
- VBMeta：descriptor、链式 vbmeta、rollback index 元数据。
- Super：LP metadata、logical partition、slot。
- Vendor/ODM：VINTF、HAL、fstab、模块。
- 导入后必须绑定 ROM Profile，显示版本/设备/ABI 匹配状态。

### 5.4 VM 创建向导

1. 选择 ROM Profile。
2. 选择 Guest Kernel/Boot Bundle。
3. 选择运行后端（仅显示 capability probe 通过的选项）。
4. 选择虚拟设备 profile。
5. 配置 vCPU、RAM、存储、userdata/CoW。
6. 配置显示分辨率、密度、输入、网络和音频。
7. 配置启动参数和调试串口。
8. 展示兼容性检查和资源预算。
9. 创建实例并执行启动前校验。

### 5.5 VM 详情与控制台

- 状态：Created/Preparing/Booting/Running/Paused/Stopping/Stopped/Failed。
- 生命周期按钮：Start、Pause、Resume、Stop、Restart、Delete。
- Console：串口、Guest log、错误筛选、复制/导出。
- Display：Surface、缩放、旋转、沉浸模式、键盘/触摸。
- Storage：分区、userdata、快照、磁盘使用。
- Devices：CPU、内存、显示、网络、输入、音频、USB（按能力显示）。
- Diagnostics：启动阶段、崩溃、后端能力、资源和兼容性问题。

### 5.6 分层设置

- App：主题、语言、通知、日志保留、默认导入目录。
- Storage：工作区、缓存、最大解包空间、保留策略。
- Runtime：默认后端、线程策略、超时、调试日志。
- VM defaults：vCPU/RAM/存储、启动等待、自动暂停。
- Virtual hardware：机器 profile、显示、输入、网络、音频。
- Guest identity/profile：只管理 Guest 自身配置和测试 profile；所有修改必须明确作用于 Guest，不修改宿主设备真实 IMEI/序列号，也不提供规避第三方设备风控/认证的伪装功能。
- Security：文件授权、网络访问、调试、密钥和审计。
- Experimental：A1/A2 后端实验开关，默认关闭且显示风险/能力状态。

## 6. ROM 与固件 Pipeline 设计

### 6.1 分层处理器

- ImportSource：SAF、File、目录和流式输入。
- ArtifactHasher：SHA-256、长度、mtime、内容身份。
- FormatProbe：魔数、文件头、扩展名只作为辅助。
- ArchiveReader：ZIP/TAR/7z 等受控读取；防 Zip Slip、符号链接逃逸和解压炸弹。
- SparseImageReader：Android sparse header/chunk/块范围校验。
- PayloadReader：payload manifest、partition metadata、操作类型和数据块。
- SuperImageReader：LP metadata、group、partition、extent、slot。
- BootImageReader：boot header v0-v4、kernel、ramdisk、vendor ramdisk、DTB。
- AvbInspector：vbmeta header、descriptor、chain、hash/hashtree metadata。
- FilesystemInspector：ext4、EROFS、F2FS、squashfs 等识别和只读解析。
- DtbInspector：FDT header、node/property、overlay 信息。
- AndroidMetadataReader：build.prop、SDK、fingerprint、ABI、VINTF、init/fstab。
- AvfImageInspector：AVF APEX、服务、工具、Microdroid 工件、版本和依赖。
- PartitionGraph：表达物理容器、super、logical partition、slot 和依赖。
- CompatibilityAnalyzer：与 Guest Kernel、设备模型和后端能力匹配。
- GuestBundleBuilder：生成可复现启动工件集合和 manifest。

### 6.2 标准输出模型

`RomArtifact`：输入身份、哈希、来源、格式、只读路径/URI。
`PartitionRecord`：name、slot、filesystem、size、offset/extent、source artifact。
`BootBundle`：kernel、dtb、ramdisk、vendor ramdisk、bootconfig、cmdline。
`AvbReport`：vbmeta、descriptor、链路和校验状态。
`VintfReport`：manifest、matrix、level、compatibility errors。
`AvfReport`：APEX/service/tool/firmware presence 与静态证据等级。
`HostCapabilityReport`：ABI、Android API、内核、设备节点权限、AVF/KVM、资源和 GPU。
`GuestCompatibilityReport`：supported/experimental/blocked + reason codes。
`GuestBundleManifest`：输入工件哈希、工具版本、变换步骤、输出哈希、profile schema。

### 6.3 安全约束

- 原始文件不可变；解包只写入应用私有 workspace。
- 对压缩比、最大文件数、路径长度、总展开大小和处理时间设置上限。
- 所有 offset/length/乘法/加法做溢出检查。
- symlink/hardlink 不允许逃逸工作区。
- 不执行 ROM 内 init 脚本、shell 脚本或未知二进制。
- AVB 报告保留真实验证状态，不把 SHA-256 文件哈希当作签名验证。
- 镜像重建必须记录所有修改、签名策略和输出哈希。

## 7. Guest Kernel / GKI / 虚拟设备计划

### 7.1 Kernel 工程

- 选定 Android Common Kernel/GKI 分支与目标 Android API 版本，建立 branch/commit lock。
- 定义 ARM64 虚拟机器 defconfig，不复制任意手机厂商 defconfig 作为通用 Guest 配置。
- 按需启用 Binder、binderfs（若 Guest 设计需要）、virtio、块设备、网络、console、input、DRM/GPU、文件系统和 Android 相关配置。
- 建立内核模块 ABI/KMI 清单，记录模块与 kernel commit、符号版本和加载顺序。
- 使用 Kleaf/Bazel 或上游要求的构建系统，输出 Image、模块、DTB、config、符号和 build manifest。
- 将 Guest Kernel 与 machine profile 绑定，不允许 UI 任意混配。

### 7.2 虚拟硬件分期

第一阶段必须：
- CPU/Guest memory、interrupt controller、timer；
- UART/virtio-console；
- virtio-blk；
- 基本设备树；
- reset/shutdown；
- 串口日志和 watchdog。

第二阶段：
- virtio-net；
- input；
- RTC/clock；
- vsock/control channel；
- 多磁盘、userdata 和 CoW。

第三阶段：
- framebuffer/scanout；
- virtio-gpu 或明确选定的图形协议；
- audio；
- clipboard；
- USB 设备代理（在 Android API/权限允许范围内）。

### 7.3 Android 启动门槛

G0：Guest Kernel 进入 early console。
G1：内核完成驱动初始化，无 panic。
G2：first-stage init 运行，fstab 和分区挂载成功。
G3：second-stage init、SELinux、property service 成功。
G4：servicemanager 与 Guest Binder 工作。
G5：zygote/system_server 启动。
G6：SurfaceFlinger 与必要 HAL 服务启动。
G7：Launcher/桌面可交互并通过长稳测试。

每级保留 boot log、kernel log、启动耗时、错误码和 profile 哈希。

## 8. A1/A2 后端接口与实现

### 8.1 统一状态机

`CREATED → VALIDATING → PREPARING → BOOTING → RUNNING`
`RUNNING → PAUSING → PAUSED → RESUMING → RUNNING`
`RUNNING/PAUSED/BOOTING → STOPPING → STOPPED`
任何阶段均可转入 `FAILED`，并保留失败阶段、错误码和日志引用。

### 8.2 Backend API

建议 C ABI 仅暴露 opaque handle 和固定宽度数据类型：

- descriptor/version/probe；
- create(profile_json/schema_version)；
- prepare/start/pause/resume/stop/destroy；
- state/query_metrics；
- send_input/resize_surface；
- attach_console/event callback；
- snapshot/restore（后续能力，可选）。

每个函数定义线程安全、阻塞行为、取消机制、回调线程、错误码和 handle 所有权。JNI 不直接暴露 C++ 对象指针到 UI。

### 8.3 A1 边界

- 先做受控 ELF 测试进程、私有 rootfs、文件映射、RPC、FD 传递。
- 只为自有/明确支持的服务添加 Bionic/API shim。
- 不声称 socket 就是 Binder 驱动；BinderCompat 仅支持明确声明的协议子集。
- 不伪造 mount/chroot/namespace 成功。
- A1 UI 永久标记“共享宿主内核”。

### 8.4 A2 边界

- 不使用 QEMU/AEMU 作为生产核心。
- 必须实现/采用独立非 QEMU Guest CPU 执行引擎；没有硬件后端就必须有软件 CPU 模拟/DBT 与 SoftMMU。
- 首先跑自控最小 ARM64 Linux Guest，再逐步接入 Android GKI。
- A2 真实 Guest Binder 来自 Guest Kernel 驱动。
- AVF Adapter 是设备能力插件，不等同于自研 VMM；仅在系统明确允许的公开接口下工作。
- 不支持的硬件功能必须显式降级或阻断。

## 9. 虚拟身份与设备配置边界

VM Profile 可以配置 Guest 可见的虚拟设备参数，例如虚拟设备型号、显示尺寸/density、CPU topology、存储容量、网络 MAC（按协议生成并保证实例唯一）、输入设备能力、时区和测试用属性集合。

对 IMEI、SIM、基带、真实序列号、硬件 attestation、Android Keystore/StrongBox、DRM/Widevine 等，不应把普通虚拟属性当作真实硬件身份。仅允许在自有 Guest 测试环境中使用明确标注的合成测试数据；不得修改宿主真实设备身份、绕过认证/风控或伪造硬件证明。每项能力必须说明是“Guest 模拟值”“Guest API 可见值”还是“真实硬件服务”。

## 10. 工具链与构建策略

- JDK 25：Gradle daemon/JVM。
- Android NDK r29：C/C++ Android ABI 构建。
- compileSdk 37：Android app compile target；minSdk/targetSdk 根据产品兼容矩阵单独确定。
- Kotlin/Compose/AGP：锁定兼容组合，统一 Version Catalog。
- CMake：Native Android 构建；每个 native 子模块有独立 target。
- Rust：通过 cargo-ndk 或统一交叉编译任务，固定 rust toolchain 和 crate 版本。
- ABI：首期 arm64-v8a；其他 ABI 只有在 Guest CPU/Host 适配验证后加入。
- Debug/Release：符号、优化、LTO、strip、崩溃符号表策略明确。
- SBOM/许可证：每个上游项目记录 commit、许可证、patch、编译选项和实际二进制产物。

CI 最少包括：
1. Kotlin lint/unit tests；
2. Gradle assemble；
3. CMake configure/build；
4. Rust fmt/clippy/test；
5. JNI ABI/symbol check；
6. image parser unit/fuzz smoke；
7. manifest/lock consistency；
8. license/SBOM check；
9. native artifact size report；
10. instrumented integration tests（可用设备/模拟测试环境时）。

## 11. 上游源码管理

`sources/upstream-repositories.tsv` 当前 50 项。必须把“已导入”“完整递归子模块”“LFS 已物化”“可构建”“已集成”分成不同状态。

每个项目维护字段：
- key、URL、upstream branch/tag/commit；
- imported commit、导入时间、子模块 commit；
- LFS pointer/object 验证；
- LICENSE/SPDX、NOTICE、patch series；
- build system、NDK/host target、ABI；
- 使用模块、调用点、是否必需；
- 构建状态和最后验证 CI。

不要默认所有上游项目都要编进 APK。Linux kernel、AOSP platform、Cuttlefish、Mesa、crosvm 等可能用于构建、参考或测试；只有真正需要的 runtime 部分才纳入 app native libraries。对大仓库按需构建、按需 checkout，避免把整个源码树打进 APK。

### 11.1 50 项源码地图

| 分类 | manifest key | 计划用途 |
|---|---|---|
| AOSP/系统基础 | aosp-manifest | 版本/项目依赖追踪、构建清单参考 |
| 虚拟设备参考 | cuttlefish、goldfish-device、goldfish-kernel | 设备配置、启动参数、Guest 驱动参考；非产品引擎 |
| Android 系统工具 | android-system-core、android-system-extras、mkbootimg、adb | sparse、partition tools、boot image、ADB 协议/工具 |
| 启动验证与安全 | avb、sepolicy | AVB 元数据和 SELinux policy 分析 |
| Kernel/GKI | android-common-kernel、kernel-superproject、kernel-manifest、kernel-configs、linux-upstream | Guest Kernel/GKI 构建、配置和补丁基线 |
| VMM/AVF | crosvm、android-virtualization-framework | AVF/VMM API、协议和实现参考；按产品策略隔离，不作为 A2 自研核心替代 |
| 图形 | gfxstream、virglrenderer、mesa、swiftshader、vulkan-headers、vulkan-loader、angle、libdrm | Guest/Host 图形协议、Vulkan/GLES、软件渲染和 DRM 适配 |
| OTA/文件系统 | payload-dumper-go、erofs-utils、e2fsprogs | payload 提取、EROFS/ext4 检查 |
| 压缩/归档 | lz4、zstd、xz、libarchive、zlib | 镜像压缩与归档读取 |
| 库与协议 | protobuf、virtio-spec、dtc、libxml2、openssl、libziparchive | manifest、virtio、DTB、XML、TLS、ZIP |
| Android Kernel 模块 | kernel-virtual-device、kernel-virtio-msg、kernel-binder | Guest 驱动/模块研究和构建 |
| Android 基础库 | libufdt、libvintf、android-logging、libprocinfo、libdmabufheap | DT、VINTF、日志、进程信息、DMA-BUF |
| 更新/分区/设备桥接 | android-update-engine、libusb | OTA 语义、USB 用户态接口 |
| Root/启动参考 | magisk | 仅用于研究启动镜像/boot 结构和兼容性；不作为 Root 绕过机制 |

注意：manifest 实际清单为 50 项，不再沿用历史草案中“73 项”的数字。后续新增项目必须先补充来源、许可证、用途、构建目标，再加入 TSV。

## 12. 详细阶段路线图

### Phase 0 — 工程基线与现状盘点
- 建立 settings.gradle.kts、root/app Gradle 配置、Version Catalog、CMake 和 Rust toolchain。
- 将现有单文件 Compose 入口拆分为 App Shell、Navigation、Design System。
- 建立 module dependency graph、错误码、日志、schema、测试。
- 对 50 个 upstream 生成 source-lock.json 和导入状态。
- 验收：干净 Runner 可构建 Debug APK；所有模块有边界；CI 绿灯。

### Phase 1 — ROM Pipeline MVP
- SAF 导入、hash、格式探测、ZIP 安全解包。
- sparse/raw、payload manifest、super LP metadata。
- boot image、vbmeta、ext4/EROFS 元数据。
- PartitionGraph、RomManifest、CompatibilityReport。
- 验收：准备固定样本集，解析结果与官方工具输出比对；损坏输入安全失败。

### Phase 2 — Kernel/Boot 工具链
- 选择目标 GKI 分支和虚拟设备 profile。
- 配置 Binder、virtio-blk、console、net、input、文件系统。
- 构建 kernel/DTB/modules，产出 boot bundle。
- 建立串口输出与 QEMU/Cuttlefish 等外部参考环境的差分测试，但不将其纳入 ZeroDroid 生产核心。
- 验收：目标 Guest Kernel 在受控测试环境进入 early boot，并可稳定输出串口日志。

### Phase 3 — Native Runtime 基础
- Backend ABI、runtime lifecycle、Guest RAM、CPU state、MMU、interrupt/timer。
- 设备总线、UART/console、virtio-mmio/PCI（按目标 profile 选定一种先实现）。
- virtio-blk、只读 backing、CoW。
- 验收：独立 Guest Kernel 启动，读取块设备、挂载测试 rootfs、正常关机/重启。

### Phase 4 — Android Guest 最小启动
- Guest boot bundle、fstab、dynamic partitions、SELinux、Binder。
- first-stage/second-stage init、property service、servicemanager。
- zygote、system_server、SurfaceFlinger 分阶段接入。
- 验收：G0-G6 每级均有自动化日志判定和人工复核。

### Phase 5 — A1 容器实验
- 作为独立模式并行开发，不阻塞 A2。
- 自有 ELF、rootfs view、RPC、FD、进程/资源管理。
- 有限 Bionic/API shim 和兼容性报告。
- 验收：自有测试服务可稳定运行；明确标注共享内核。

### Phase 6 — 设备交互
- console、display、input、network、audio、clipboard、vsock。
- 图形优先软件 framebuffer/scanout，再选择一条明确的 GPU 协议栈。
- 验收：可显示 Guest 桌面并完成触摸、键盘、网络测试。

### Phase 7 — VM 管理与稳定性
- VM 列表、Profile、快照、CoW、恢复、日志、崩溃恢复、资源限额。
- 多实例、存储配额、温控/内存压力保护。
- 验收：长时间运行、冷启动重复性、数据隔离和故障恢复。

### Phase 8 — 发布准备
- 兼容性设备矩阵、ROM 白名单/限制说明、SBOM、许可证、隐私、安全审计。
- Release build、签名、崩溃符号、升级和数据迁移。
- 验收：公开声明与真实通过测试的功能一致。

## 13. 测试与质量门槛

### 13.1 Image Parser
- 有效/损坏/截断/恶意 ZIP、sparse、payload、super、boot、vbmeta 样本。
- 随机 fuzz、整数溢出、offset 边界、超大展开量、重复文件、符号链接。
- 与 AOSP 官方工具或独立解析器差分验证。
- 不允许解析失败后静默生成“成功”报告。

### 13.2 Guest Runtime
- CPU 指令/异常测试、MMU 权限、内存越界、IRQ、timer、virtio queue。
- Guest panic、非法 I/O、设备 reset、Host app lifecycle、后台限制。
- Stop/kill/restart、低内存、存储不足、温控降频。
- 所有 native 线程退出可 join；FD、mmap、buffer 无泄漏。

### 13.3 Android Guest
- 每个 G0-G7 启动门槛有固定检测器。
- Binder transaction、服务注册、HAL 缺失和 SELinux denial 归档。
- 启动失败必须标明最后成功阶段及第一条关键错误。
- 不能只看屏幕黑/亮判断启动状态。

### 13.4 性能指标
- ROM 扫描 MB/s、峰值 RSS、临时磁盘峰值。
- VM 冷启动/恢复时间、Guest RAM、Host RSS、CPU 占用。
- CoW 写放大、块 I/O 延迟、网络吞吐。
- Display FPS/input latency/audio underrun。
- 记录设备型号、Android build、kernel、backend、profile 和测试负载。

## 14. 风险与技术决策记录

| 风险 | 影响 | 对策/决策门槛 |
|---|---|---|
| 普通 Android 不开放 KVM/AVF 权限 | 无法走硬件后端 | 能力探测；不能访问就明确阻断或使用自研软件后端 |
| 自研 ARM64 CPU 模拟/DBT 工程量巨大 | A2-SW 时间和性能风险 | 先最小指令集/最小 Guest；分阶段扩展；不宣称完整 ISA |
| GSI 缺少匹配 vendor/ramdisk/kernel | 无法启动 | Guest Bundle compatibility gate |
| Binder/HAL/图形复杂 | Android 启动停滞 | 先 console、块设备、Binder、核心服务，逐级推进 |
| 源码体量大 | CI 磁盘耗尽 | 50 个矩阵 Job、并发限流、单 Job 单仓库、完成即清理 |
| 并发 Push | non-fast-forward | 重试/rebase 或改用 artifact fan-in 汇总提交；验证目录级冲突 |
| Git LFS pointer 被误当源码 | 工件不完整 | 对象物化检查、pointer 扫描、下载失败即失败 |
| 上游许可证不兼容 | 发布风险 | SBOM、LICENSE/NOTICE 审核、按模块裁剪 |
| 图形协议堆叠 | 工程复杂度失控 | 先 framebuffer；只选一条 GPU path |
| 伪造设备身份的误用 | 合规/安全风险 | 仅提供 Guest 合成测试 profile，不触碰宿主身份/attestation |

## 15. 完成定义（Definition of Done）

模块只有满足以下条件才可标记为完成：
1. 源码实现已提交，非空壳类/占位 API。
2. 单元测试与边界测试通过。
3. 输入/输出、错误码、线程安全、资源所有权有文档。
4. 至少一个真实调用方集成。
5. CI 构建产物可复现。
6. 日志可定位失败。
7. 性能/内存/磁盘指标有实测数据。
8. 上游许可证与来源已记录。
9. UI 显示的能力与实际测试结果一致。
10. 更新模块状态、源码地图和架构决策记录。

## 16. 近期执行顺序（不可跳步）

1. 盘点并固定现有工程：检查 Gradle、Manifest、Compose 入口、目录、当前构建是否完整。
2. 建立 Version Catalog / JDK25 / NDK r29 / compileSdk37 构建基线。
3. 建立 core:model、core:common、core:jobs、core:storage、core:capability。
4. 实现 native:image 的格式探测、sparse、payload、super、boot、AVB、EROFS/ext4 解析。
5. 建立 ROM Analyzer 和可用的 Compose ROM 导入/报告 UI。
6. 建立 Guest Profile、Kernel build profile 和 GKI 构建工作流。
7. 实现 Backend ABI、console、Guest memory、CPU、interrupt/timer、virtio-blk。
8. 先启动最小 Linux Guest，再启动 Android Guest。
9. 增加 display/input/network，最后 audio/GPU/高级设备。
10. 独立推进 A1 兼容容器，不将其冒充完整 VM。
11. 完成 VM 管理、设置、诊断、快照、稳定性和发布。

**当前开发优先级：Phase 0 → Phase 1 → Phase 2 → Phase 3。** 在 ROM pipeline 和 Guest Kernel/Runtime 尚未具备可验证产物前，不应把主要开发资源转向大量 UI 装饰或高级 GPU 功能。


## ROM/Guest 全分区处理规格

详细实现要求见 [`docs/architecture/rom-partition-virtualization-handbook.md`](../architecture/rom-partition-virtualization-handbook.md)，涵盖 ROM 容器、所有主要 Android 分区、文件系统、Boot Image、GKI、DTB/DTBO、AVB、VINTF/HAL、Guest 虚拟硬件、CoW、版本差异和验收门槛。该手册是 ROM pipeline 与 Guest Boot 阶段的实施细化规格。


## Guest Display & Runtime Session Activity

- 详细规划：[`docs/architecture/guest-display-runtime-session-activity-plan.md`](../architecture/guest-display-runtime-session-activity-plan.md)
- 覆盖 Guest 启动状态机、SurfaceFlinger 到 Host SurfaceView 的图形链路、VirtIO 显示设备、帧队列/Fence、输入回传、截图/录像/转发、运行时快照、Compose Material 3 页面线框、Native/Kotlin 目录和 D0–D7 验收。
- 当前状态：PLANNED。按先 Software Framebuffer + SurfaceView，再 Guest Kernel Display Device，再 Android Guest Graphics 的顺序实施；GPU 加速与完整 VM Runtime Snapshot 后置。


## ANGLE 图形引擎与 Guest Display 加速

- 详细规划：[`docs/architecture/angle-graphics-backend-integration-plan.md`](../architecture/angle-graphics-backend-integration-plan.md)
- ANGLE 仅作为 GLES/EGL API 转换与图形执行后端；Guest GPU 虚拟化、命令传输、Scanout、Host 呈现、Capture 均保持独立模块。
- 推荐顺序：ANGLE Android 构建 PoC → Host ANGLE + SurfaceView → Software Framebuffer 合成 → Guest Scanout → Guest Android 图形栈 → Remote GLES → Buffer Sharing/Fence 优化。
- 当前状态：PLANNED，尚未代表已构建或集成 ANGLE。


## DroidVM 上游参考实现与多 Hypervisor 研究

DroidVM 已纳入外部源码研究清单，固定 revision 为 5412389651e3077bbac2614c1f8ab269d2d97c4a。源码目标路径为 third_party/upstream/DroidVM-master/，由独立工作流执行完整克隆、递归 submodule 初始化和 Git LFS 物化。研究规格见 docs/research/DROIDVM_RESEARCH_NOTES.md。

研究优先级：
1. Gunyah、GenieZone、Linux KVM 的 Host capability probe 和 VM lifecycle 差异。
2. App ↔ privileged daemon IPC、最小权限操作和故障恢复。
3. VMM 设备模型、VirtIO、Guest RAM、IRQ、vCPU 和退出处理。
4. 磁盘镜像、COW、快照、NAT/bridge、VirtFS、显示与输入。
5. Android GSI Guest 的额外启动要求：Guest Kernel/GKI、DTB、ramdisk、Binder、SELinux、VINTF/HAL、AVB 和 Android 图形栈。

边界：DroidVM 上游包含 crosvm 与 QEMU。ZeroDroid 只借鉴架构、协议和测试方法；QEMU 不进入 ZeroDroid 生产执行核心。任何代码复用须单独审查 GPL-3.0、子模块许可证、依赖闭包和架构适配。源码导入不等于 ZeroDroid 功能集成。


## 双 GKI 内核引擎与 ACK 源码工作区

- Host GKI 与 Guest Kernel 是两个独立内核构建目标，均以 ACK/GKI 为源码基础；Native VMM 是连接两者的用户态运行时，不是第三套内核。
- Host/Guest 首个共同源码基线为 `common-android16-6.12`；两者独立配置、补丁、构建输出、Binder IPC 域和测试记录。Android 17/6.18 作为单独升级评估，不与 6.12 混用 KMI 结论。
- 完整源码由 `.github/workflows/sync-ack-gki-kernels.yml` 使用官方 kernel manifest + `repo sync` 获取，工作区位于 `kernel/ack/`；同步后上传包含 `.repo` 元数据和 source lock 的 workflow artifact。
- 项目仓库只维护 Host/Guest 配置、补丁、脚本、manifest 和版本锁文件，不把数 GB 上游源代码写入普通 Git 历史。
- 详细架构：`docs/architecture/dual-gki-kernel-engine.md`；同步与构建：`docs/development/KERNEL_SOURCE_SYNC.md`。
- 状态：工作流与目录说明已加入开发分支；完整源码仍需运行 Actions workflow 才能确认下载成功。


## 免 Root GSI 虚拟化产品分级与总体架构

- [双内核引擎与免 Root GSI 虚拟化总体方案](docs/architecture/zero-root-gsi-virtualization-overall-plan.md)
- 产品分级：Level A Native Hypervisor、Level B OEM Host Service、Level C Cooperative Host、Level D Userspace Compatibility。
- 实施边界：AVF/KVM/Gunyah/GZVM 使用各自正式接口；Binder 控制面鉴权；Guest/Host Binder 双域隔离；Hook 仅用于兼容性/观测，不用于绕过权限或伪造 VM。
- 端到端验收：Hypervisor VM smoke test、Guest Kernel boot、Android GSI Launcher、图形/输入/存储/网络和稳定性测试。
