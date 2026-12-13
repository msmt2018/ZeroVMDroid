# ZeroVMDroid

## 开发规划与源码地图

- [全模块开发计划、架构基线与阶段验收](docs/development/MASTER_DEVELOPMENT_PLAN.md)
- [源码地图、模块职责与依赖索引](docs/development/SOURCE_CODE_MAP.md)
- [ROM 分区与 Guest 虚拟化技术手册](docs/architecture/rom-partition-virtualization-handbook.md)
- [Guest 启动、实时渲染与 Session Activity 完整规划](docs/architecture/guest-display-runtime-session-activity-plan.md)
- [DroidVM 上游源码研究与边界说明](docs/research/DROIDVM_RESEARCH_NOTES.md)
- [多 Hypervisor 后端架构与 ARM64 设备能力模型（KVM / Gunyah / GZVM / AVF）](docs/architecture/multi-hypervisor-backend-architecture.md)
- [上游源码清单、许可证与克隆导入说明](docs/development/UPSTREAM_SOURCE_ADDITIONS.md)
- [双内核、Hypervisor 隔离源码与 Kleaf 构建计划](docs/architecture/dual-kernel-hypervisor-isolation-build-plan.md)
- [Hypervisor / Stage-2 / VGIC / IOMMU / SMMU 源码地图](virtualization/README.md)


**面向 Android 手机端的免 Root Android 虚拟化与兼容运行时**

> 技术方向：用户态进程级容器化（User-space Process Containerization）+ 混合指令转译（Hybrid Instruction Translation）+ 受控系统调用/运行时兼容层（System-call & Runtime Compatibility Layer）+ 原生虚拟机后端（KVM / Gunyah / GZVM / AVF，在设备支持时启用）。

ZeroVMDroid 的目标是在不要求宿主设备 Root 的前提下，导入 Android ROM / GSI，解析镜像和系统组件，并根据宿主设备能力选择合适的运行后端。除设备已开放的原生虚拟化能力外，项目研究两种互补的免 Root 技术路线：路线一“用户态 Binder + 容器隔离”同时包含共享宿主内核容器与内置独立 Guest Kernel Runtime 两种执行形态；路线二不采用 QEMU/AEmulator；若研究纯用户态系统模拟，必须作为独立实验引擎实现 CPU 执行、Guest 内存、异常/中断和虚拟设备，且不得冒充 Hypervisor 级隔离。独立 Guest Kernel 无论是否使用 QEMU，都必须具备真实 CPU 执行、Guest 内存、异常/中断和虚拟设备能力。两条路线的系统完整度、性能和隔离边界不同，不能混称为同一种虚拟机。项目不把利用系统漏洞提权或 Hook 宿主系统并绕过安全边界作为成立前提。

**本项目需要识别 GSI 内置的 AVF 用户空间栈，但不能把它与可独立工作的 Hypervisor 混为一谈。** 某些 Android 13+ AOSP 产品配置可以把 `com.android.virt` APEX、`virtualizationservice`、`crosvm`、`vm` 工具和 Microdroid 工件编入系统镜像；GSI 是否实际包含、启用并能运行这些组件，必须检查镜像内容与产品配置，不能只按 Android 版本推断。pKVM 则由匹配的 GKI/内核构建并在设备启动链的 EL2 阶段初始化；`pvmfw`、Bootloader 信任链、固件、CPU 虚拟化扩展和设备策略也参与其中。因此，system.img 中存在 AVF 用户空间组件，不代表它单独携带可在任意宿主上工作的 pKVM，也不代表 L1 Guest 自动拥有创建 L2 VM 的能力。

## 目录

- [1. 项目目标与非目标](#1-项目目标与非目标)
- [2. 核心概念与架构边界](#2-核心概念与架构边界)
- [3. 总体架构](#3-总体架构)
- [4. Android 版本与设备能力矩阵](#4-android-版本与设备能力矩阵)
- [5. GSI / ROM 镜像解析与处理流程](#5-gsi--rom-镜像解析与处理流程)
- [6. 三类运行后端](#6-三类运行后端)
- [7. 用户态容器与兼容层](#7-用户态容器与兼容层)
- [8. 混合指令转译](#8-混合指令转译)
- [9. Hook、拦截与系统边界](#9-hook拦截与系统边界)
- [10. 虚拟设备与 Android 框架适配](#10-虚拟设备与-android-框架适配)
- [11. 安全模型与隔离](#11-安全模型与隔离)
- [12. 性能、资源与稳定性策略](#12-性能资源与稳定性策略)
- [13. 模块划分建议](#13-模块划分建议)
- [14. 分阶段实施路线](#14-分阶段实施路线)
- [15. 验收标准](#15-验收标准)
- [16. 参考资料](#16-参考资料)\n- [免 Root 双路线详细设计](docs/architecture/non-root-runtime-backends.md)
- [双引擎工程目录、后端 ABI、模块边界与分阶段验收蓝图](docs/architecture/dual-engine-implementation-blueprint.md)

## 1. 项目目标与非目标

### 1.1 目标

1. **免 Root 导入**：在普通 Android 应用权限范围内导入用户有权使用的 ROM、GSI、OTA 包和分区镜像。
2. **镜像理解**：识别 Android 启动镜像、动态分区、文件系统、AVB 元数据、Android 版本、CPU ABI、API level、VINTF 和关键系统组件。
3. **按能力选后端**：优先使用设备真实支持且应用可访问的虚拟化接口；否则明确降级到用户态兼容模式或报告不可运行。
4. **Guest 系统隔离**：将 Guest 文件系统、属性、进程视图、服务端点、网络配置和生命周期与宿主应用状态分开管理。
5. **混合兼容**：对同架构代码优先原生执行；仅对不兼容 ABI、指令或系统接口采用翻译/代理。
6. **可诊断**：每个 ROM 导入和启动阶段输出结构化能力报告、失败原因、资源占用和日志。
7. **双路线免 Root 技术架构**：路线一为用户态 Binder + 容器隔离，包含 A1 共享宿主内核容器和 A2 内置独立 Guest Kernel Runtime；路线二为自主软件执行实验引擎 + 独立 Guest Kernel，不复用 QEMU/AEmulator。若没有硬件虚拟化，必须自行提供 CPU 模拟/DBT 与 SoftMMU，不能只靠 Binder 仿真启动内核。

### 1.2 非目标与不可承诺事项

- 不承诺任意 Android 手机都能在免 Root 条件下启动完整 Android Guest。
- 不承诺任意 GSI 可脱离匹配的 Guest Kernel、ramdisk、HAL 和虚拟设备直接启动。
- 不承诺用户态 Hook 可以替代 EL2 Hypervisor、KVM 或内核驱动。
- 不承诺仅靠库劫持即可完整模拟 Android Framework、Binder、HAL、SELinux 和所有硬件服务。
- 不通过隐藏 Root、伪造设备安全状态、规避应用完整性校验或压制第三方 RASP 来定义虚拟化能力。兼容层只处理 Guest 自身或经授权测试目标的接口适配，不突破宿主 Android 的权限边界。

## 2. 核心概念与架构边界

需要严格区分以下对象：

| 对象 | 所在层 | 职责 | 是否等于虚拟机内核 |
|---|---|---|---|
| GSI（system.img 等） | Guest 用户空间/系统分区 | 通用 Android Framework、系统应用和系统库 | 否 |
| Guest Kernel | Guest 内核态 | 调度、内存、驱动、Binder、文件系统等 | 是 |
| Guest ramdisk / init | Guest 启动阶段 | first-stage init、挂载分区、加载模块、启动服务 | 否 |
| GKI | Android 内核分发架构 | 通用内核核心与模块接口体系 | 是一种内核构建/分发形态，不是 Hypervisor |
| KVM | Host 内核虚拟化接口 | 在 CPU/平台支持时提供硬件辅助虚拟化 | 不是 Android GSI 的组成部分 |
| pKVM | EL2 Hypervisor 能力 | 为受保护虚拟机提供更强隔离 | 不是普通应用可自行创建的用户态组件 |
| AVF | Android 虚拟化框架 | `com.android.virt` APEX、VirtualizationService、API、vm 工具及平台组件及 Microdroid 支持组件 | 可作为系统镜像的一部分交付；是否存在/启用须检查产品构建 |
| VMM（ZeroDroid Native VMM；AVF/crosvm 仅作为平台参考，不作为本项目生产运行时依赖） | Host 用户空间 | 创建 vCPU、分配内存、提供虚拟设备后端 | 否 |
| User-space Container | Host 用户空间 | 复用宿主内核运行隔离/适配后的 Guest 用户态组件 | 否 |
| Library Shimming | 进程 ABI 边界 | 为 Guest 进程提供兼容库、符号映射和调用代理 | 否 |

### 2.1 关键纠正：GSI 不等于完整 VM 镜像

Android GSI 是基于 AOSP 构建的通用系统镜像，主要解决 Treble 设备上的 system/vendor 接口兼容。某些 GSI 产品构建可以包含 AVF 的系统侧组件（例如 `com.android.virt` APEX），这正是 ZeroVMDroid 要扫描和复用的 ROM 内置能力。与此同时，完整 VM 启动还需要可工作的 Guest Kernel、ramdisk、设备模型和启动参数；AVF APEX 不是 Hypervisor 本身。pKVM 属于 GKI/内核启动链的一部分，并依赖 EL2、Bootloader、固件与平台实现。

因此，ZeroVMDroid 的镜像导入器必须分别识别：

- system / system_ext / product / vendor / odm；
- `com.android.virt` APEX、`virtualizationservice`、`vm`、crosvm、Microdroid 相关二进制/配置/测试组件；
- boot / init_boot / vendor_boot / vendor_dlkm / odm_dlkm；
- vbmeta / vbmeta_system / dtbo / vendor image；
- super.img 中的 logical partitions；
- OTA payload、稀疏镜像和压缩封装。

如果输入只有 system GSI，项目应将它视为 Guest 系统分区候选，而不是宣称已经获得可启动 VM。

### 2.2 “抛弃宿主系统”的正确含义

虚拟机可以让 Guest Android 拥有独立的内核、用户空间、根文件系统和虚拟设备视图；但它仍然依赖宿主 Android 提供的应用进程、内存、文件描述符、调度、图形显示、网络和可访问的虚拟化接口。免 Root 应用不能替换或接管宿主内核，也不能在普通权限下自行进入 EL2。

用户态容器模式则共享宿主内核，不能称为完整独立内核虚拟机。产品界面和文档必须明确显示当前运行模式。

## 3. 总体架构

    ┌──────────────────────────────────────────────────────────┐
    │                  ZeroVMDroid Android App                  │
    │ Compose UI · ROM Import · VM Profiles · Console · Logs    │
    └───────────────────────────┬──────────────────────────────┘
                                │
    ┌───────────────────────────▼──────────────────────────────┐
    │                  VM Orchestrator / API                    │
    │ Lifecycle · Capability Policy · Resource Quota · Events  │
    └──────────────┬──────────────────────────┬────────────────┘
                   │                          │
    ┌──────────────▼─────────────┐  ┌─────────▼────────────────┐
    │ ROM Image Pipeline        │  │ Host Capability Detector │
    │ Probe / Unpack / Verify   │  │ ABI / KVM / AVF / RAM     │
    │ Partition Map / VINTF     │  │ Kernel / SELinux / APIs   │
    │ Mount / Transform / Cache │  │ Device & Graphics         │
    └──────────────┬─────────────┘  └─────────┬────────────────┘
                   │                          │
    ┌──────────────▼──────────────────────────▼────────────────┐
    │                    Runtime Backend Router                 │
    └──────────────┬─────────────────────┬─────────────────────┘
                   │                     │
          ┌────────▼────────┐   ┌────────▼─────────┐
          │ Native VM       │   │ User-space       │
          │ AVF / KVM       │   │ Container Runtime│
          │ VMM + Guest     │   │ Host Kernel      │
          │ Kernel + GSI    │   │ Shared Kernel    │
          └────────┬────────┘   └────────┬─────────┘
                   │                     │
          ┌────────▼─────────────────────▼────────┐
          │ Guest Compatibility Services          │
          │ ABI Loader · Library Shims · Syscall  │
          │ Proxy · Binder/IPC Bridge · Device API│
          └───────────────────┬───────────────────┘
                              │
          ┌───────────────────▼───────────────────┐
          │ Storage · Graphics · Input · Network  │
          │ Audio · Clipboard · Sensors · Console │
          └───────────────────────────────────────┘

### 3.1 启动决策优先级

1. 检测设备 ABI、内核版本、可访问的虚拟化接口、AVF 服务能力和资源上限。
2. 如果系统公开提供受支持的 AVF/VM 管理能力，且应用权限、设备策略和 Guest 工件满足要求，优先使用该路径。
3. 如果存在可用的硬件辅助虚拟化后端和合法的 VMM 集成条件，使用原生 VM 路径。
4. 如果没有 VM 后端，评估 Guest 用户空间是否能在共享宿主内核下运行；只有在系统调用、Bionic、Binder、属性服务、文件系统和 HAL 依赖可满足时，才允许启用容器实验模式。
5. 如果关键 ABI 或内核能力不兼容，停止启动并给出具体缺失项。不得将失败模式伪装成完整 VM。

## 4. Android 版本与设备能力矩阵

**Android 版本只能作为初筛线索，最终必须以设备实际能力探测为准。** 系统版本、设备首发版本、Linux 内核版本、厂商内核配置、CPU EL2/虚拟化扩展、AVF 服务和应用权限并不等价。

| 宿主系统/设备情况 | 可合理预期的基础能力 | 虚拟化判断 | ZeroVMDroid 策略 |
|---|---|---|---|
| Android 5–6 | 旧式分区/启动布局，厂商定制内核差异大 | 不应假设有 GKI、AVF 或可访问 KVM | 以镜像解析、静态分析和有限用户态实验为主 || Android 7–8 | Treble 之前或过渡期设备较多，内核差异显著 | 不应假设存在统一虚拟化接口 | 探测内核/ABI；默认不承诺完整 Guest VM |
| Android 9 | Treble GSI 生态已存在；system-as-root 取决于设备配置 | Treble/GSI 不代表 KVM/Hypervisor | 支持 GSI 解析和 VINTF 检查；VM 能力单独检测 |
| Android 10 | system-as-root 和动态分区架构成为重要变化 | Android 10 本身不意味着 AVF/pKVM 或 GSI 自带虚拟化 | 解析 dynamic partitions、boot/ramdisk；后端按设备能力决定 |
| Android 11 | GKI、vendor_boot 等架构在新设备上逐步采用 | GKI 是内核模块/接口架构，不等于 VM 可用 | 识别 boot header、vendor_boot、KMI 和模块依赖 |
| Android 12 | 新设备中 GKI 5.10+ 要求进一步明确；boot header v4 等 | 仍不能只凭 Android 12 推断 AVF 可用 | 加强 GKI/模块/VINTF 兼容性检查 |
| Android 13+ | AOSP 提供 AVF 参考实现；产品可将 `com.android.virt` APEX 纳入 system image；pKVM 需要相应 GKI/内核与设备启动链 | 不能仅凭版本或 GSI 标签判定；官方 AVF 参考实现以 ARM64 为主，x86_64 主要用于非受保护 VM 测试 | 扫描 APEX/服务/工具/Microdroid 工件，并分别检测 Host pKVM 与 L1→L2 能力 |
| Android 14–新版本 | AVF 能力与设备实现持续演进，功能受具体产品配置约束 | 不能推断所有机型开放相同能力 | 运行时探测、按能力配置后端，不按版本硬编码 |

### 4.1 Android 7–9 的“虚拟化核心”问题

Android 7–9 并不存在一个可以普遍依赖、由 GSI 自动携带的分离式虚拟化核心。部分 SoC/设备可能有 ARM 虚拟化扩展、厂商 Hypervisor 或专用虚拟化方案，但这不代表普通应用可以访问，也不代表对应 Guest Android 启动链已经标准化。

对旧设备应分别检查：

- CPU 是否提供硬件虚拟化扩展，固件是否启用；
- Host Kernel 是否配置并启用相应 KVM/虚拟化能力；
- /dev/kvm 等接口是否存在且应用进程实际有权访问（存在节点不等于可用）；
- SELinux、应用沙箱和系统服务是否允许使用；
- 是否存在可用 VMM、虚拟设备模型和匹配 Guest Kernel；
- Guest 是否能获得必要的 Binder、图形、存储和网络设备。

若条件不满足，只能进入用户态兼容实验路径，不能将其描述为完整硬件虚拟机。

### 4.2 Android 10+ 的关键区别

Android 10 的重要变化包括 system-as-root 和动态分区等镜像/启动架构变化。Android 13 起 AOSP 提供 AVF 参考实现，并允许产品把 `com.android.virt` APEX 纳入系统镜像；但这不意味着所有 Android 13+ GSI 都启用了 AVF，更不意味着任意 L1 Guest 都能嵌套启动 L2。GKI 与 pKVM 的内核实现、Bootloader/EL2 初始化、pvmfw 和硬件能力必须配套。

## 5. GSI / ROM 镜像解析与处理流程

### 5.1 导入阶段

    Input ROM / GSI / OTA
            │
            ▼
    Format Probe
            │
            ├── payload.bin / OTA ZIP
            ├── super.img / sparse image
            ├── raw ext4 / EROFS
            ├── boot / vendor_boot / init_boot
            └── vbmeta / dtbo / metadata
            │
            ▼
    Safe Extraction (bounded workspace)
            │
            ▼
    Partition Inventory + Metadata
            │
            ▼
    Filesystem & Android Metadata Analysis
            │
            ├── build.prop / API level / ABI
            ├── VINTF manifests & compatibility matrix
            ├── init rc / fstab / SELinux policy metadata
            ├── linker namespaces / native libraries
            └── kernel config / modules / boot header
            │
            ▼
    Compatibility Report + Runtime Profile
            │
            ▼
    Backend Selection → Guest Preparation

### 5.2 镜像格式处理

| 格式/组件 | 处理目标 | 相关上游组件/技术 |
|---|---|---|
| Android sparse image | 识别 sparse header、校验块范围、展开为 raw | libsparse |
| super.img / logical partitions | 读取 LP metadata，枚举并提取逻辑分区 | Android partition tools / liblp |
| OTA payload.bin | 读取 payload manifest、分区操作与数据块 | update_engine 相关格式 |
| boot.img | 解析 boot header、kernel、ramdisk、cmdline | mkbootimg / unpack_bootimg |
| vendor_boot.img | 解析 vendor ramdisk fragments 与模块表 | Android boot image v4 |
| init_boot.img | 提取 generic ramdisk | Android 13+ 常见启动布局 |
| vbmeta | 解析 AVB descriptors、链式 vbmeta 和哈希/签名元数据 | AVB |
| ext4 / EROFS | 只读检查、文件清单、受控提取 | e2fsprogs / erofs-utils |
| dtb / dtbo | 解析硬件描述和 overlay 元数据 | dtc |
| 压缩数据 | 识别格式、限制解压比和总展开量 | lz4 / zstd / xz |

### 5.3 镜像处理原则

- 原始输入只读保存；所有修改在独立工作副本执行。
- 在解包前校验长度、偏移、块数、整数溢出和压缩展开上限。
- 对未知文件系统或损坏镜像采取失败关闭，不猜测偏移继续解析。
- 保留原始 AVB/vbmeta 元数据和校验结果；任何变更都必须记录输入/输出哈希及变更清单。
- 不把关闭 Verified Boot、删除校验或伪造签名作为默认“兼容修复”。
- 解析结果生成机器可读 manifest，便于复现、差异比较和回归测试。
- 分区挂载/提取优先采用只读、沙箱化工具，避免把 ROM 中的脚本当作可信宿主命令执行。

### 5.4 兼容性报告

每个导入工件生成报告，至少包含：

- 镜像格式、大小、SHA-256、来源和导入时间；
- Android release、SDK/API level、CPU ABI、系统指纹；
- 分区清单、文件系统类型、动态分区布局；
- boot header、kernel release、ramdisk 类型和模块清单；
- VINTF manifest 与 compatibility matrix 检查结果；
- AVB 元数据状态和签名链信息；
- Guest Kernel 是否存在、是否与目标虚拟设备匹配；
- 宿主能力匹配结果、可选后端和阻断原因；
- 预计内存、磁盘、CPU 和图形需求。

## 6. 三类运行后端

### 6.1 Native VM：硬件辅助虚拟机

这是最接近“独立 Android Guest”的路径。Guest 使用独立内核和用户空间，通过虚拟 CPU、内存和设备模型运行。

组成：

- Host 提供的受支持虚拟化接口（KVM/AVF 等，具体取决于设备）；
- VMM 管理 vCPU、Guest memory 和虚拟设备；
- Guest Kernel + ramdisk + GSI/system/vendor 组合；
- virtio 或平台定义的虚拟块设备、网络、控制台、输入和图形设备；
- VM 生命周期、快照/停止、资源限制和错误恢复。

**免 Root 限制：** 普通 APK 不能自行加载内核模块、启用 EL2、修改宿主内核配置或绕过 SELinux。AVF/KVM 是否可用必须通过公开接口和实际权限验证。若设备只允许系统组件或特权服务访问，普通应用不能假定可直接调用。

### 6.2 User-space Container：共享宿主内核（路线一 A1）

A1 容器模式不是完整虚拟机。它将可兼容的 Guest 用户态文件系统放入独立目录树/进程环境中，但进程仍运行在宿主 Linux Kernel 上。

可研究的隔离/适配要素：

- 独立 rootfs 视图和只读系统层；
- 私有临时目录、数据目录、缓存和进程状态；
- 文件描述符与 Unix socket 的受控代理；
- 进程启动器、ELF loader 和动态库搜索路径；
- 受限的 syscall/API 适配；
- 用户态网络栈或受控网络代理；
- 资源配额、生命周期和崩溃隔离。

Android 普通应用沙箱通常无法任意创建完整 Linux namespace、挂载命名空间、修改 cgroup 或使用特权 mount。实现必须以 Android 实际授予的权限为边界。没有相应权限时，采用应用私有目录、进程级代理和受限运行环境，不得声称具备完整 Linux 容器隔离。

#### 6.2.1 Built-in Guest Kernel Runtime：独立内核执行形态（路线一 A2）

A2 是路线一的第二种执行形态：在应用内置完整 Guest Kernel Runtime/VMM，启动处理后的 GSI，而不是将 GSI 的用户态进程直接放到宿主内核上。Guest Kernel 拥有独立的内存/CPU 执行上下文、异常与中断处理、Guest Binder 驱动、设备树和虚拟设备；Guest init、分区挂载、SELinux、属性服务、servicemanager、zygote、system_server、SurfaceFlinger 和 Guest HAL 按 Android 启动链依次运行。

A2 启动工件必须按 profile 配套：Guest Kernel Image、DTB、bootconfig/cmdline、initramfs/vendor ramdisk、system/vendor/product/system_ext、动态分区元数据、vbmeta/AVB 配置和 virtio 设备模型。仅有 system.img 不足以启动完整系统。

A2 的执行后端采用插件接口：

- **硬件辅助插件**：设备真实支持且应用获准使用时接入 AVF/KVM。Shizuku Shell 授权不自动赋予 `/dev/kvm`、AVF 私有服务或 EL2 访问权限。
- **内置非 QEMU 软件插件**：若不依赖 Host KVM/AVF，必须内置 CPU 模拟/DBT、SoftMMU、异常/中断、定时器和虚拟设备模型。可由项目自研或其他非 QEMU 引擎实现。
- **QEMU TCG 插件**：可复用为纯软件执行后端，但它属于路线二的明确实现方案，必须如实标注依赖，不得将其称为“无 QEMU”。

A2 与 A1 共用镜像解析、ROM 预处理、CoW、Guest Profile、设备桥接、日志和 UI；但 A2 的 Binder 是 Guest Kernel 内真实驱动，A1 的 Binder 则是用户态兼容/代理机制，二者不可混淆。

**A2 的标准启动顺序：**
```text
ROM/GSI 导入与校验
  → sparse/payload/super 解包、分区识别和文件系统分析
  → 匹配 Guest Kernel + DTB + ramdisk + vendor + 虚拟设备 profile
  → 建立只读 backing image 与独立 userdata/CoW 层
  → 初始化 Guest RAM、vCPU、定时器、中断控制器和 virtio 设备
  → 加载 Kernel、DTB、ramdisk、bootconfig/cmdline
  → Guest Kernel early boot
  → first-stage init / fstab / logical partitions
  → second-stage init / SELinux / property service
  → servicemanager / hwservicemanager / vndservicemanager
  → zygote / system_server / SurfaceFlinger / HAL
  → Android Guest READY
```

A2 不是“Binder 容器自动升级成虚拟机”：它是同一产品路线下的独立内核执行后端，必须独立完成启动、设备和内核兼容性验证。

### 6.4 ROM 内置 AVF 与 L1 → L2 嵌套虚拟化（本项目重点研究方向）

本项目把“AVF-in-ROM”定义为独立检测与运行路径：导入 Android GSI/ROM 后，先确认该系统镜像是否实际包含 AVF 用户空间组件，再判断它作为 L1 Guest 运行时是否具备启动 L2 的条件。

**需要分别识别的层次：**

| 层次 | 关键对象 | 来源/职责 |
|---|---|---|
| L0 / 物理设备 | ARM64 EL2、固件、Bootloader、Host Kernel、pKVM | 提供真正的硬件虚拟化与隔离基础 |
| L0 VMM / Host Android | AVF Host、VirtualizationService、crosvm 或其他 VMM | 创建并管理 L1 VM；分配 vCPU、内存和虚拟设备 |
| L1 Guest Kernel | Guest GKI/内核、KVM 驱动及相关配置 | L1 内核是否能再次充当 Hypervisor，决定能否创建 L2 |
| L1 Guest Android userspace | `com.android.virt` APEX、VirtualizationService、`vm`、crosvm、Microdroid 管理组件 | 提供 Android 侧 AVF API、VM 生命周期和 Guest 管理逻辑 |
| L2 Guest | Microdroid 或其他受支持 Guest 工件 | 由 L1 的 VMM/Hypervisor 路径启动 |

**关键区别：AVF userspace 存在 ≠ pKVM 已在 L1 可用 ≠ Nested Virtualization 可用。**

- `com.android.virt` 是 AVF 的 APEX 交付形态，包含/提供系统侧虚拟化服务与工具；它可以出现在 Android system image 中。
- pKVM 是与内核紧密集成的 Hypervisor 实现。AOSP 架构说明其在启动时由 Bootloader 将内核带入 EL2，随后内核降权至 EL1，而 pKVM 继续运行于 EL2。
- pVM firmware（`pvmfw`）来自设备启动分区/固件链，不应假定只靠解包 system.img 就能得到可用的受保护 VM 信任链。
- L1 Guest 即使有 `vm` 命令和 AVF APEX，也只有在外层 VMM 透传/暴露虚拟化扩展、L1 内核具备可用的嵌套虚拟化实现、相关设备节点/接口和策略允许时，才可能启动 L2。
- “Microdroid 能在普通非受保护 VM 中运行”与“L1 能启动受保护 pVM”是两种不同能力；不得把前者当作 pKVM 嵌套能力证明。

**官方已知边界：** AOSP AVF 架构文档当前说明参考实现以 ARM64 为支持目标；x86_64 是非受保护 VM 的测试用途。AOSP AVF 入门文档还明确指出其示例在 Cuttlefish 上运行，并且 Cuttlefish 不支持 protected VM（仅支持 non-protected VM）。因此不能把“在 Cuttlefish 启动 AVF/Microdroid”直接等同于“Cuttlefish 已验证 pKVM protected nested virtualization”。实际支持范围应以目标分支、设备配置和运行测试为准。

#### AVF ROM 静态扫描

ROM Analyzer 增加 `AvfImageInspector`，扫描并记录：

- APEX：`com.android.virt` 是否存在、版本、签名/安装状态、manifest 与依赖；
- 服务：VirtualizationService 相关 init rc、service declaration、VINTF 声明和权限配置；
- 工具：`/apex/com.android.virt/bin/vm`、crosvm、相关 helper binaries 是否存在；
- Microdroid：boot/system/vendor/instance 镜像模板、配置、manifest、AVB 公钥/签名工件；
- Kernel：Guest boot image 中的 kernel release、config、KVM/pKVM 相关配置、模块和符号线索；
- Firmware：是否提供 pvmfw 工件；标记其是否来自真实设备启动链，而不是误把 system 分区文件当作可替代固件；
- ABI：ARM64 / x86_64、ELF class、动态依赖和 APEX ABI；
- Runtime policy：VM 管理权限、SELinux policy、服务可见性和构建变体线索。

静态扫描结果只能给出“存在/缺失/疑似配置”，不能单独证明硬件虚拟化可用。最终结果必须由运行时探测和启动测试确认。

#### L1 → L2 能力验证状态机

```text
ROM imported
   |
   v
AVF APEX + service + vm tool detected?
   | no
   +--> AVF_NOT_BUNDLED
   |
  yes
   |
   v
Guest kernel has usable KVM/nested-virt support?
   | no
   +--> AVF_USERSpace_ONLY
   |
  yes
   |
   v
Outer VMM exposes required virtualization extensions?
   | no
   +--> NESTED_VIRT_NOT_EXPOSED
   |
  yes
   |
   v
L1 can open virtualization backend and create VM?
   | no
   +--> PERMISSION_OR_BACKEND_BLOCKED
   |
  yes
   |
   v
Launch unprotected Microdroid test VM
   |
   +--> PASS: L1_L2_UNPROTECTED
   |
   v
Protected VM prerequisites independently verified?
   | no
   +--> PROTECTED_VM_UNAVAILABLE
   |
  yes
   |
   v
Run platform-supported protected VM test
   |
   +--> PASS: L1_L2_PROTECTED (only with verified platform support)
```

不要只通过检查 `/apex/com.android.virt/bin/vm` 文件存在就判定成功。命令行工具能否执行、调用权限、service 可用性、Guest kernel 能否访问虚拟化后端、外层 VMM 是否暴露 nested virtualization，必须分别验证。

### 6.5 原生虚拟化与两种免 Root 后端的关系

ZeroVMDroid 将运行时分为两条互补路径，而不是把它们视为同一种虚拟化：

| 维度 | Native AVF/KVM（设备支持时） | 路线一 A1：共享内核容器 | 路线一 A2：内置独立内核 | 路线二：QEMU TCG |
|---|---|---|---|---|
| 执行位置 | Host Kernel / 平台 AVF 服务 | Host App 进程，复用 Host Kernel | 内置 VMM/Guest Kernel Runtime | Host App native runtime，模拟 Guest CPU/设备 |
| 权限 | 由设备公开 API 和系统授权决定；可选 Shizuku Shell 辅助 | 普通 App 沙箱 | 普通 App 沙箱；硬件加速插件另需平台授权 | 普通 App 沙箱；不要求 `/dev/kvm` |
| CPU | 硬件辅助虚拟化 | Guest 用户态同架构原生执行 | AVF/KVM 或内置软件 CPU 模拟/DBT | TCG 动态翻译/解释执行 + SoftMMU |
| Guest Kernel | 独立 Guest Kernel | 无独立 Guest Kernel，共享 Host Kernel | 独立 Guest Kernel | 独立 Guest Kernel |
| 适用场景 | AVF/KVM 可用且权限、工件匹配 | 指定 Android 用户态程序/服务的兼容运行 | 不依赖 QEMU 的独立 Guest 系统运行 | 纯用户态软件模拟、完整 Guest 启动链 |
| 性能 | 通常优于软件模拟 | 通常较低额外 CPU 开销，但兼容层/服务代理有成本 | 取决于硬件加速或软件模拟；必须实测 | 通常明显低于硬件虚拟化，依负载和设备而变化 |
| 关键限制 | Shell UID 2000 / Shizuku 不等于 Root，也不保证 AVF/KVM 管理权限 | 不能靠用户态 IPC 模拟补出 Guest Kernel、驱动和完整 HAL | 无硬件后端时必须实现完整 CPU/内存/设备模拟，Binder 仿真不够 | TCG 不提供宿主硬件加速；仍需匹配 Guest Kernel、ramdisk、vendor 和虚拟设备模型 |

**Engine A 实施原则**

1. 路线一必须同时实现 A1 共享宿主内核容器和 A2 内置独立 Guest Kernel Runtime，不能只做 A1。
2. A1 仅运行经过适配的用户态进程；A2 必须有完整的 vCPU/Guest memory/异常中断/虚拟设备执行层，并按 Guest 启动顺序启动 GSI。
3. A2 优先探测受支持的 AVF/KVM 插件；若产品要求完全不依赖宿主 KVM/AVF，则必须提供内置非 QEMU CPU 模拟/DBT 引擎及 SoftMMU。
4. Shizuku/无线调试只作为用户明确授权的辅助通道；它提供的是受限 shell 身份，不是 Root，也不能自动绕过 SELinux、signature permission 或服务端授权。
5. 不假设能够任意接管系统 `virtualizationservice` 或重写系统 crosvm 参数；优先使用受支持 API/命令和独立 VM 配置。
6. L1 Guest 内的 AVF 能力必须单独测试。Host AVF 可用不代表 L1 具有 nested virtualization。

**Engine B 实施原则**

1. 使用用户态 VMM/CPU 模拟器执行 Guest 指令，采用 DBT + SoftMMU 或解释执行；CPU 指令翻译和 Guest 设备模型是两个不同子系统。
2. Guest EL1/特权指令由模拟 CPU/虚拟机执行引擎处理，不是把特权指令“翻译成 EL0 指令”就能等价获得硬件 EL1/EL2。
3. 不同 ISA 的 Guest 需要完整的指令语义、异常、内存模型、原子操作、MMU/TLB 和设备中断模拟。
4. Guest 图形优先采用可维护的 virtio-gpu/gfxstream 或软件渲染方案；ANGLE 是 Host 图形 API 翻译层，不会自动把任意 Guest GPU 驱动变成可用的虚拟 GPU。
5. 路线 B 明确采用 QEMU TCG 作为纯用户态 CPU/系统模拟候选；需验证 Android NDK 构建、目标 machine、VirtIO 设备、图形与存储后端。QEMU TCG 不依赖宿主 KVM，但性能和包体积必须实测。
6. Engine B 的“全机型兼容”只代表不依赖硬件 KVM 的设计目标，不代表所有手机都能流畅启动完整 Android。必须根据 ISA、内存、图形和设备模型能力给出支持等级。

### 6.3 Compatibility / Analysis Mode：兼容与分析模式

当 Guest 缺少内核或无法满足虚拟机启动条件时，提供不执行完整系统启动的模式：

- 静态解析系统库、Framework 组件和 APK；
- 检查 ELF、动态链接依赖、符号版本和 ABI；
- 分析 init 配置、VINTF、属性和服务声明；
- 对可安全加载的用户态组件做隔离测试；
- 输出缺失 Guest Kernel、HAL 或虚拟设备的明确原因。
该模式用于开发和诊断，不冒充正在运行的完整 Android VM。


### 6.6 免 Root 双路线实施说明

项目的两种免 Root 方案已拆分为独立设计文档，包含 Binder 协议边界、PRoot/ptrace/seccomp/Hook 的适用限制、memfd/ashmem 差异、Guest 启动工件、QEMU TCG/SoftMMU、VirtIO、Shizuku Shell 授权边界、模块目录和分阶段验收：

**[《免 Root 双路线技术方案：用户态 Binder 容器、内置独立内核与 QEMU TCG》](docs/architecture/non-root-runtime-backends.md)**

核心选型：

- **路线一 A1 — User-space Binder + Shared-kernel Container（无 QEMU）**：共享宿主 Linux Kernel，面向指定用户态程序/服务的兼容运行，不承诺原版完整 GSI 直接启动。
- **路线一 A2 — Built-in Guest Kernel Runtime**：在产品内置独立 Guest Kernel 执行引擎，完成 vCPU、Guest memory、异常/中断、虚拟设备和完整 GSI 启动链；硬件加速可接 AVF/KVM，纯软件模式必须内置非 QEMU CPU 模拟/DBT 实现。
- **路线二 — Pure User-space Backend（QEMU TCG + 独立 Guest Kernel）**：由 TCG 模拟 Guest CPU，通过 SoftMMU 和虚拟设备运行独立 Guest Kernel；适合纯软件完整系统启动研究，但性能、内存和图形成本更高。
- **Shizuku / ADB Shell**：仅作为用户授权的 Host 操作代理。Shell UID 不是 Root；不以系统漏洞提权、绕过 SELinux 或对宿主系统进程实施未授权 Hook 作为产品能力。
- **Native AVF/KVM**：仍是设备确实支持且应用获准访问时的独立优先路径，不与上述两种免 Root 软件后端混为一谈。

## 7. 用户态容器与兼容层

### 7.1 Process Runtime

每个 Guest profile 具有独立配置：

- rootfs/system tree；
- data、cache、tmp 和日志目录；
- ABI、环境变量、属性视图；
- 进程白名单/启动入口；
- 文件访问策略；
- 网络代理配置；
- CPU、内存、文件大小和进程数限制；
- 进程树、退出码和崩溃信息。

### 7.2 Library Shimming

Library Shimming 用于解决明确的用户态 ABI 不匹配，不是对整个 Android 系统的万能替代。

建议按层实现：

1. **ELF/ABI 检测**：识别 ELF class、machine、动态段、依赖库、符号版本和 relocation 类型。
2. **Loader 策略**：为目标进程提供隔离的库搜索路径和受控加载入口。
3. **符号适配**：仅对已定义的兼容 API 做 wrapper、参数转换和返回值转换。
4. **系统服务代理**：将受支持的 Guest API 请求转成宿主应用有权执行的操作。
5. **缺失能力报告**：遇到 Binder/HAL/SELinux/内核接口不可模拟时明确拒绝或降级。

不要把宿主私有系统库直接复制进 Guest 并假定 ABI 稳定。Android linker namespace、Bionic、VNDK、系统库版本和 vendor ABI 都会影响兼容性。

### 7.3 Syscall Compatibility

用户态 syscall 代理仅适用于受控进程和明确的兼容目标。它无法把一个依赖不同内核配置、驱动、Binder 内核接口或特权能力的完整 Android 系统变成可运行系统。对于无法在应用沙箱中合法完成的操作，应由 VM 后端承担，或报告不支持。

## 8. 混合指令转译

混合转译的目标是避免“所有代码都解释执行”的性能损失：

- Guest 与 Host ISA 一致且 ABI 兼容：优先原生执行；
- ISA 相同但用户态 ABI 不同：使用 loader、libc/Bionic 兼容层和 API shims；
- 少量不兼容指令/运行时调用：使用定向翻译或 thunk；
- 不同 ISA 的用户态二进制：只有在存在可靠的动态二进制翻译器时才启用；
- Guest Kernel、特权指令和硬件驱动：不能靠普通用户态指令翻译器替代，必须由匹配的 VM/内核方案提供。

建议分离以下组件：

| 组件 | 职责 |
|---|---|
| ISA Detector | 检查 Host/Guest ISA 与特性集合 |
| ELF Loader | 装载和验证目标 ELF |
| ABI Mapper | 映射调用约定、结构体布局和数据类型 |
| Translation Dispatcher | 将可翻译的执行片段派发到翻译后端 |
| Native Fast Path | 兼容时直接执行 |
| Syscall/API Bridge | 代理受支持的系统调用/API |
| Translation Cache | 缓存经过验证的翻译结果并绑定版本/哈希 |
| Diagnostics | 记录未支持指令、符号和 ABI 错误 |

首个可交付版本应先完成同架构 Guest 用户态的 ELF/依赖分析和 API 兼容层，不要一开始承诺跨架构完整 Android 系统转译。

## 9. Hook、拦截与系统边界

项目中“Hook/拦截”应定义为可审计的兼容性机制，而不是任意控制宿主系统。

允许的工程边界：

- 在 ZeroVMDroid 自己创建和管理的进程内，对明确的动态库接口做兼容包装；
- 对自己拥有的文件描述符、IPC 通道和虚拟设备后端做代理；
- 在应用公开 API 范围内提供存储、网络、剪贴板、输入等桥接；
- 在自建 Guest VM 中实现虚拟设备和 Guest 内部接口；
- 通过结构化策略控制 Guest 可访问的宿主资源。

不应作为设计前提：

- 从普通 APK 注入或修改其他应用进程；
- 通过隐藏、篡改或绕过宿主 SELinux/权限策略获得特权；
- Hook 宿主内核、修改内核代码或假设能加载未经授权的内核模块；
- 伪造设备完整性、签名校验或安全状态；
- 将拦截第三方安全检测、RASP 或认证逻辑作为兼容性成功标准。

**关键结论：** 用户态 Hook 只能改变它有权控制的进程/接口行为，不能替代 Hypervisor，也不能获得宿主内核没有授予的权限。完整 Guest Kernel 必须由真实 VM 后端运行。

## 10. 虚拟设备与 Android 框架适配

Android Guest 启动不只是“把 system.img 挂载起来”。Guest Framework 需要可用的内核接口和设备服务。

| 子系统 | VM 后端/容器模式的适配方向 |
|---|---|
| Block Storage | 虚拟块设备、只读基础镜像、可写 overlay/data 镜像 |
| Console | Guest 串口/控制台、启动日志和崩溃信息 |
| Network | 虚拟网卡、NAT/代理、端口映射和网络隔离 |
| Graphics | 虚拟 GPU/软件渲染/宿主图形 API 桥接；能力按设备验证 |
| Input | 虚拟触摸、键盘、鼠标和旋转事件 |
| Audio | 受控音频输入输出代理 |
| Binder | Guest 内部 Binder 由 Guest Kernel 支持；跨 Host/Guest IPC 使用明确协议桥接 |
| Sensors | 通过授权的宿主传感器 API 代理，提供可配置的虚拟传感器 |
| Camera | 通过 Camera API 代理或明确标记不支持 |
| Power / Battery | 提供 Guest 可见的虚拟电源状态 |
| Clipboard / Share | 显式用户授权的数据通道 |

容器模式无法仅凭复制 /system 分区就自然获得独立 Binder 驱动、HAL 服务和硬件设备。对不支持的服务必须提供能力占位/禁用策略，而不是无限制地转发宿主系统服务。

## 11. 安全模型与隔离

- **最小权限**：宿主应用只请求实现功能所必需的权限；不要求 Root。
- **工件隔离**：ROM 解包和解析在独立工作目录完成，限制文件数、解压比、总容量、路径深度和符号链接。
- **路径安全**：防止 Zip Slip、路径穿越、硬链接/符号链接逃逸和覆盖应用数据。
- **输入不可信**：ROM 中的 init 脚本、二进制、属性文件和配置仅作为数据分析，不在 Host 上执行。
- **资源限制**：设置最大 Guest 内存、CPU 时间、磁盘配额、进程数和后台运行限制。
- **网络隔离**：Guest 默认无入站暴露；端口转发和局域网访问必须由用户明确启用。
- **数据保护**：Guest data 独立存储；删除 VM 时清晰提示数据影响；敏感数据可选择加密。
- **完整性**：记录镜像哈希、签名元数据和修改记录；不伪造可信验证结果。
- **故障边界**：Guest 崩溃不得导致宿主应用崩溃；解析器和翻译器都必须有超时、边界检查和错误恢复。

## 12. 性能、资源与稳定性策略

### 12.1 性能优先级

1. 原生 VM + 硬件辅助虚拟化（设备实际支持时）。
2. 同架构 Guest 原生执行 + 低开销虚拟设备。
3. 同架构用户态容器 + 最小必要 shim。
4. 少量指令/ABI 的定向翻译。
5. 跨架构动态二进制翻译（成本高，作为后续独立子项目评估）。

### 12.2 内存管理

- 镜像导入采用流式解析，避免将整个 ROM 读入内存。
- 大型分区优先只读映射或按需读取。
- Guest 基础系统层只读，写入落到独立 overlay/data。
- VM 内存分配前检查宿主可用内存和系统低内存状态。
- 对后台 VM 设置更严格资源限制和可恢复状态。

### 12.3 可观测性
统一记录阶段事件：

IMPORT → PROBE → EXTRACT → VERIFY → ANALYZE → PLAN → PREPARE → BOOT → READY → STOP

每个阶段输出耗时、输入输出大小、哈希、错误码、后端选择和资源快照。日志应支持导出脱敏诊断包。

## 13. 模块划分建议

建议按职责划分，避免 UI、镜像解析和 VM 后端互相耦合：

| 模块 | 职责 | 主要语言/技术建议 |
|---|---|---|
| app | 应用入口、导航、权限和生命周期 | Kotlin、Jetpack Compose、Material 3 |
| feature-rom | ROM/GSI 导入和管理界面 | Kotlin |
| feature-vm | VM 列表、创建向导、运行控制 | Kotlin |
| feature-console | 控制台、日志、诊断 | Kotlin |
| core-model | 镜像、分区、Guest profile、能力模型 | Kotlin / Rust DTO |
| core-orchestrator | 状态机、任务编排、后端路由 | Kotlin |
| image-probe | 镜像格式探测和元数据提取 | Rust / C++ |
| image-tools | sparse、LP、boot、AVB、文件系统处理封装 | Rust / C++ |
| compatibility-report | VINTF、ABI、ELF、库依赖检查 | Kotlin / Rust |
| runtime-api | 统一 VM/容器后端接口 | Kotlin + JNI |
| runtime-avf | 受支持的 Android AVF 集成 | Kotlin / Java，按平台 API 能力实现 |
| runtime-vmm | VMM、虚拟设备和 Guest 生命周期 | Rust |
| runtime-container | 应用沙箱内的进程级实验运行时 | Kotlin / Rust |
| abi-loader | ELF 与动态链接兼容性分析 | Rust / C++ |
| library-shim | 受控的库/API 适配 | C/C++ / Rust |
| instruction-translate | 后续独立的指令翻译后端 | Rust / C++ |
| device-bridge | 图形、输入、网络、音频等代理 | Kotlin / Rust |
| diagnostics | 日志、指标、崩溃和导出 | Kotlin / Rust |

模块接口应先稳定定义，再选择具体依赖。不要把一个开源 VMM 或镜像工具的存在误当成 Android APK 已具备调用它的权限。

## 14. 分阶段实施路线

### Phase 0 — Host Capability & Image Inventory

- 建立设备能力探测模型；
- 检测 ABI、内核信息、AVF 可用性和公开虚拟化接口；
- 支持常见 ROM/GSI/OTA 文件识别；
- 输出完整镜像清单和兼容性报告；
- 明确区分“可解析”“可准备”“可启动”。

**退出条件：** 对样本镜像能够给出可复现的分区、版本、ABI、启动工件和阻断原因报告。

### Phase 1 — ROM Image Pipeline

- 实现 sparse、super/LpMetadata、payload、boot/vendor_boot/init_boot、vbmeta 探测；
- 接入文件系统只读分析；
- 建立安全解包、哈希、缓存和 manifest；
- 增加畸形镜像与边界测试。

**退出条件：** 不修改原始文件即可解析并验证一组真实 ROM/GSI 样本。

### Phase 2 — Runtime Abstraction & AVF Feasibility

- 定义统一 RuntimeBackend API；
- 实际验证 AVF 在目标设备上的权限和工件要求；
- 设计 VM profile、资源限制和状态机；
- 先完成最小 Guest 工件验证，不宣称通用 GSI 启动。

**退出条件：** 至少在一台确认支持的设备上完成受支持接口的端到端原型；不支持设备可准确报告原因。

### Phase 3 — Guest Boot & Virtual Devices

- 路线一 A1 先完成共享内核用户态容器原型；路线一 A2 与路线二分别验证独立 Guest Kernel Runtime 接口和 CPU/VMM 后端；路线二集成 QEMU TCG，先完成串口启动和最小 VirtIO 设备；
- 准备匹配 Guest Kernel、ramdisk 和 system image；
- 完成存储、控制台、网络和基础输入输出；
- 加入启动超时、崩溃恢复和日志采集。

**退出条件：** Guest Kernel 成功启动，分区挂载正确，Guest Android 启动链可诊断。

### Phase 4 — User-space Container & Library Shimming

- 只针对可在宿主内核上运行的用户态目标开展；
- 实现 ELF/依赖检查、受控 loader 和小范围 API shims；
- 逐项验证文件、进程、IPC 和网络边界；
- 无法模拟的 Binder/HAL/内核能力列入明确不支持清单。

**退出条件：** 目标用户态程序可重复运行，隔离和权限边界经过测试。

### Phase 5 — Hybrid Translation & Optimization

- 在有明确样本和测试集后评估指令转译；
- 建立 native fast path、翻译缓存和 ABI 回归测试；
- 测量启动时间、CPU、内存、I/O 和图形延迟；
- 不以“支持所有 ABI/所有 ROM”作为阶段目标。

### Phase 6 — Productization

- Compose + Material 3 VM 管理界面；
- ROM 导入向导、虚拟机创建、运行控制和设置；
- 诊断导出、崩溃报告、数据备份和清理；
- 设备兼容性数据库和自动化测试矩阵。

## 15. 验收标准

| 领域 | 最低验收条件 |
|---|---|
| 镜像解析 | 格式识别正确；分区大小/偏移校验；原始文件不被修改 |
| 安全 | 畸形镜像、路径穿越、压缩炸弹和超大文件测试通过 |
| 能力检测 | Android 版本不作为唯一判断；记录真实后端可用性 |
| VM 后端 | 明确证明 Guest 使用独立 Guest Kernel，而非仅挂载 system.img |
| 容器后端 | 文档明确共享 Host Kernel；权限边界和资源限制可验证 |
| ABI 兼容 | ELF、依赖、符号和调用约定有自动化测试 |
| 虚拟设备 | 每项设备能力有实现、禁用或不支持状态 |
| 稳定性 | 启动失败可恢复；Guest 崩溃不拖垮 Host UI |
| 性能 | 记录启动时间、CPU、峰值内存、I/O 和温控影响 |
| 可追踪性 | 每个 ROM profile 记录输入哈希、版本、配置和运行后端 |

## 16. 参考资料

以下官方文档用于界定 Android 镜像、内核和虚拟化能力。具体设备支持仍以设备实现和运行时探测结果为准。

- [Android Virtualization Framework overview](https://source.android.com/docs/core/virtualization) — AVF 的定位、组件和适用平台。
- [AVF architecture](https://source.android.com/docs/core/virtualization/architecture) — pKVM、EL2、VMM 和虚拟机架构。
- [Try AVF](https://source.android.com/docs/core/virtualization/tryavf) — 将 `com.android.virt` APEX 纳入系统镜像并验证 pKVM 的官方步骤。
- [AVF AOSP source](https://android.googlesource.com/platform/packages/modules/Virtualization/) — VirtualizationService、crosvm、vm 工具、Microdroid 与测试代码。
- [Generic Kernel Image (GKI)](https://source.android.com/docs/core/architecture/kernel/generic-kernel-image) — GKI、ACK、KMI 与 vendor modules。
- [Kernel overview](https://source.android.com/docs/core/architecture/kernel) — Android Kernel、ACK 与 GKI 的关系。
- [Partitions overview](https://source.android.com/docs/core/architecture/partitions) — system/vendor 分区、动态分区和镜像布局。
- [Shared system image / GSI](https://source.android.com/docs/core/architecture/partitions/shared-system-image) — GSI 的目的以及 Treble/VINTF 兼容关系。
- [System-as-root](https://source.android.com/docs/core/architecture/partitions/system-as-root) — Android 9/10 启动分区布局差异。
- [Generic boot partition](https://source.android.com/docs/core/architecture/partitions/generic-boot) — boot、generic ramdisk 与 init_boot。
- [Vendor boot partitions](https://source.android.com/docs/core/architecture/partitions/vendor-boot-partitions) — vendor_boot 和 ramdisk fragments。
- [Kernel modules overview](https://source.android.com/docs/core/architecture/kernel/modules) — GKI modules 与 vendor modules。

---

## 项目原则

1. **先验证硬件和平台能力，再选择虚拟化路径。**
2. **GSI 可以包含 AVF 用户空间组件；但 pKVM、pvmfw、EL2 与 nested virtualization 仍依赖匹配的内核、启动链、固件和外层 VMM。**
3. **完整 VM 必须有 Guest Kernel、启动链和虚拟设备；A1 用户态容器共享 Host Kernel，A2 和路线二运行独立 Guest Kernel。**
4. **免 Root 是权限约束，不是绕过宿主安全机制的技术承诺。**
5. **优先实现可验证的镜像解析、能力检测和 VM 后端；再扩展用户态兼容与指令转译。**
6. **免 Root 技术路线一包含无 QEMU 共享内核容器 A1 与内置独立内核 A2；路线二为 QEMU TCG 独立内核。独立内核模式必须具备真实 CPU/VMM 执行层，不能以 Binder 模拟代替。所有路线均不得伪造宿主权限或虚拟化能力。**


## Compose UI Prototype and GSI Adaptation Guide

- [Jetpack Compose Material 3 VM UI prototype source](app/src/main/java/com/zerovmdroid/ui/ZeroVMDroidApp.kt) — initial screen scaffold for dashboard, ROM import, compatibility report, VM configuration, boot console and settings. UI actions are currently demonstration state only; this file is not yet wired to a Gradle Android application module or real VM backend.
- [GSI Guest boot and ROM adaptation guide](docs/architecture/gsi-guest-boot-and-rom-adaptation-guide.md) — complete import/partition analysis pipeline, AVF permission boundaries, Guest boot milestones, versioned compatibility profiles, gralloc provenance and acceptance criteria.

The repository currently has no root Android Gradle app/module configuration. The UI source is an initial code scaffold; Gradle integration, Navigation/ViewModel/StateFlow, SAF picker, analyzer and backend lifecycle wiring remain subsequent implementation tasks. The prototype must not be represented as a runnable VM app until those parts and a build/test pipeline are added.

## ROM 与 Guest 虚拟化技术手册

- [ROM 全分区解析、虚拟化适配与 Guest 启动工程手册](docs/architecture/rom-partition-virtualization-handbook.md)


## ANGLE 图形引擎集成规划

- [ANGLE + Guest Display 图形后端完整架构与实施计划](docs/architecture/angle-graphics-backend-integration-plan.md)


## 双 GKI 内核引擎与 ACK 源码

- [Host GKI / Guest Kernel 双内核引擎架构](docs/architecture/dual-gki-kernel-engine.md)
- [ACK/GKI 完整源码同步、版本锁定与构建指南](docs/development/KERNEL_SOURCE_SYNC.md)
- [Kernel 源码工作区说明](kernel/README.md)
- [Host GKI Engine 配置边界](kernel/host-gki/README.md)
- [Guest Kernel Engine 配置边界](kernel/guest-kernel/README.md)
- 手动工作流：`.github/workflows/sync-ack-gki-kernels.yml`（在 Actions 中运行后下载完整源码 artifact）。

## 免 Root GSI 虚拟化总体方案

- [双内核引擎与免 Root GSI 虚拟化总体方案](docs/architecture/zero-root-gsi-virtualization-overall-plan.md)
