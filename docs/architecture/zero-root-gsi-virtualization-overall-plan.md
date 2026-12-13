# ZeroVMDroid 双内核引擎与免 Root GSI 虚拟化总体方案

> 文档状态：目标架构、产品分级、工程实施计划与验收规范。不是已经具备所有 Hypervisor 能力、已经完成内核构建或已经启动 GSI 的证明。
> 核心原则：免 Root 是由设备/OEM/ROM 正式授予的虚拟化能力实现的，不是 APK 通过 Hook、隐藏或权限绕过制造出来的。

## 1. 总体目标

ZeroVMDroid 目标是在 ARM64 Android 真机上运行独立 Android GSI Guest。产品要区分设备是否具备硬件虚拟化能力、系统是否向应用开放能力、是否存在 OEM Host Service，以及只能运行用户态兼容环境的情况。

工程包含两个独立内核构建目标和一个用户态 VMM：
- **Host GKI Engine**：物理 Android 设备的宿主内核，管理宿主硬件、内存、调度、真实设备驱动以及平台正式提供的虚拟化接口。
- **Guest Kernel Engine**：VM 内运行的 ARM64 Guest Kernel，启动 Guest Android、挂载虚拟分区、提供 Guest Binder 和虚拟硬件驱动。
- **Native VMM Runtime**：用户态虚拟机监控器与设备模型，负责 VM 生命周期、Guest 工件、vCPU、内存区域、虚拟中断和设备模型。
- **ZeroDroid Android Client**：Compose + Material 3 应用，导入 ROM/GSI、设备能力检测、VM 创建配置、运行控制、显示/输入和诊断。
- **可选 OEM Host Service**：系统镜像预装、由 OEM/ROM 维护者授权的特权服务，提供受限 Binder API。

Host GKI 和 Guest Kernel 都以 Android Common Kernel (ACK)/GKI 源码体系为主要基础，但它们是不同内核实例、不同构建目标、不同配置与产物。Binder 是 Android IPC 子系统，不是 Hypervisor，也不是 VM 隔离机制。

## 2. 术语和组件边界

### 2.1 Host GKI
物理设备上正在运行的宿主内核。Host GKI 不一定由 ZeroDroid APK 安装或替换；在量产设备上通常由设备厂商/ROM 提供。它必须与该设备的 boot chain、vendor modules、DTB/DTBO、firmware、AVB 和 KMI 配套。

### 2.2 Guest Kernel / Guest GKI
虚拟机内部的 Linux/Android 内核。负责 Guest EL1 执行环境、Guest 页表、Guest 中断、Guest Binder、VirtIO 驱动、文件系统、Android init 与 GSI 启动。Guest Kernel 不承载宿主设备厂商驱动，不与 Host Binder 域共享。

### 2.3 Native VMM
运行在 Host userspace 或受控系统服务环境中的 VM 管理进程。通过正式的 Hypervisor UAPI/AVF API 使用底层能力。它不是内核，也不能凭自身创建 EL2 或补出缺失的内核驱动。

### 2.4 Hypervisor
实际管理 Guest CPU、Stage-2 地址转换和虚拟化陷入的硬件/固件/内核层。KVM、Gunyah、GZVM 和 AVF 的 API、权限模型、能力范围并不相同。

## 3. 总体架构

```text
+---------------------------------------------------------------+
|                    ZeroDroid Android Client                   |
| Compose / Material 3 / ROM Import / VM Wizard / Display/Input |
+------------------------------+--------------------------------+
                               | approved Binder / API / RPC
+------------------------------v--------------------------------+
|                  Host Control Plane (optional)                |
| OEM ZeroDroid Host Service | Policy | VM Registry | SELinux    |
+------------------------------+--------------------------------+
                               |
+------------------------------v--------------------------------+
|                    Native VMM Runtime                         |
| VM lifecycle | Guest RAM | vCPU threads | Device Models       |
| VirtIO | Console | Block | Net | Input | Display | Snapshot    |
+------------------------------+--------------------------------+
                               | backend-specific UAPI
+------------------------------v--------------------------------+
|                   Hypervisor Backend Layer                    |
| AVF Backend | KVM Backend | Gunyah Backend | GZVM Backend      |
+------------------------------+--------------------------------+
                               |
+------------------------------v--------------------------------+
|                     Host GKI / Device OS                      |
| ACK/GKI | KVM/pKVM where available | Gunyah/GZVM driver       |
| Host Binder | SELinux | IOMMU/SMMU | Vendor modules | DTB     |
+------------------------------+--------------------------------+
                               |
                        ARM64 hardware / EL2
                               |
+------------------------------v--------------------------------+
|                        Guest VM                                |
| Guest Kernel (ACK/GKI-derived) | Guest Binder | VirtIO drivers |
| Guest DTB | ramdisk | bootconfig | system/vendor/product      |
| userdata (per-VM CoW) | Android Framework | SurfaceFlinger     |
+---------------------------------------------------------------+
```

**边界规则：**
1. Host GKI 管真实设备，Guest Kernel 管虚拟设备；两者不共享内核地址空间。
2. Guest Binder 仅服务 Guest Android。Guest 不能直接访问 Host Binder context。
3. Host 与 Guest 控制面使用经过鉴权的 Binder 服务、Unix domain socket、vsock 或明确版本化 RPC。
4. KVM/Gunyah/GZVM 必须分别适配各自 UAPI；统一的是 VMM 上层接口，不是伪造统一 ioctl。
5. 设备 GPU、摄像头、基带、UFS、触控等物理设备不能因 Guest 需要就默认直通。

## 4. 双 GKI 内核工程

### 4.1 Host GKI Engine
职责：
- ACK/GKI ARM64 基线、Kleaf/Bazel 构建、KMI/ABI 检查。
- 平台真实设备驱动和 vendor modules 兼容。
- 设备已有 KVM/pKVM 或厂商 Hypervisor 驱动的能力验证。
- Stage-2、GIC/VGIC、Generic Timer、Guest memory、IRQ 等由平台 Hypervisor 实现的能力。
- IOMMU/SMMU、DMA 隔离、共享内存授权和回收。
- Host Binder、SELinux、设备节点权限、内核模块签名和加载策略。
- boot/vendor_boot/init_boot、DTB/DTBO、vbmeta、firmware、vendor_dlkm/system_dlkm 兼容。
- Host 性能、温控、调度、内存压力和崩溃诊断。

Host GKI 的开发原则：优先基于设备厂商/ROM 已提供的、可启动且匹配 KMI 的 GKI/ACK 内核。不能假设任意通用 GKI Image 可替换某台手机的完整 boot chain。普通 APK 不负责刷新宿主内核。

### 4.2 Guest Kernel Engine
职责：
- ARM64 Guest boot、内存布局、页表和异常入口。
- Guest DTB/bootconfig，描述 vCPU、RAM、GIC、timer、console、VirtIO 和 reserved-memory。
- Guest Binder/Binderfs（按 Android 版本和目标系统配置）。
- VirtIO MMIO 起步：console、block、rng、net；之后 input、GPU、audio。
- EROFS/ext4/F2FS、动态分区、first-stage init、SELinux、Android init。
- Guest GSI 所需 VINTF/HAL 合同与虚拟设备描述。
- 独立 Guest config、patch set、Image、modules、DTB 和测试。

Guest Kernel 不能直接复用 Host vendor modules。Guest Kernel 是否基于同一 ACK manifest revision，取决于目标 Android GSI 和 Guest ABI，但首期可以从同一 ACK branch 建立独立配置以降低变量。

### 4.3 Binder 双域
- Host Binder：服务真实 Android Host Framework 和受控 Host Service。
- Guest Binder：服务 Guest Android Framework、servicemanager、系统服务与应用。
- 两个 Binder 实例在不同内核上下文中运行，设备节点/context 配置独立。
- Host Service 向 Guest 暴露的是有限 VM 控制 API，不是把 Host Binder driver 透传给 Guest。
- Guest 不得拥有宿主服务管理器权限；对外 RPC 必须有 caller identity、授权、协议版本、资源配额和审计日志。

## 5. 免 Root 产品能力分级

分级表示设备能力和产品运行路径，不是“通过技术绕过权限”的层级。运行时探测结果必须附带证据和缺失原因。

### Level A — Native Hypervisor

**目标：** 设备提供可用的 KVM、Gunyah、GZVM 或正式可用 AVF 接口；普通客户端不需要 Root。

路径：
1. Client 探测系统版本、ABI、Hypervisor/AVF feature 和公开服务。
2. 选择受支持的 Backend Adapter。
3. 通过应用获准访问的正式 API 创建 VM。
4. VMM 分配 Guest RAM、创建 vCPU、设置 Guest entry、IRQ/timer 和虚拟设备。
5. 加载 Guest Kernel、DTB、ramdisk、bootconfig 和分区镜像。
6. 启动 Guest Android，呈现画面、输入和存储。

限制：
- /dev/kvm 或其他节点存在，不代表普通应用有权限。
- Root 不会自动产生 EL2 或 Hypervisor firmware。
- AVF API 可用性、VM 类型和权限由 Android 版本、设备配置及系统策略决定。
- 不能把 AVF 的受保护 VM 能力等同于通用可启动任意 GSI 的 VM 能力；必须验证 Guest 镜像格式、设备接口和资源限制。

### Level B — OEM Host Service

**目标：** OEM 或 ROM 维护者在系统镜像中预装 ZeroDroid Host Service，由它以系统允许的身份调用 Hypervisor backend；普通 APK 通过 Binder 请求操作。

组成：
- privileged/system service 或 native daemon；
- 明确 SELinux domain/type 与最小化 sepolicy；
- signature permission / allowlisted caller / UID 校验；
- VM 生命周期 API；
- 资源配额、并发限制、审计日志；
- Host VMM 与 Hypervisor backend；
- 系统升级和服务版本兼容策略。

Binder API 建议：
- getCapabilities()
- listVmProfiles()
- createVm(profile, imageSet)
- startVm(vmId)
- stopVm(vmId)
- pauseVm(vmId)
- resumeVm(vmId)
- getVmState(vmId)
- attachConsole(vmId)
- getDisplayChannel(vmId)
- deleteVm(vmId)

安全规则：
- 不向普通 APK 暴露任意 ioctl、任意路径读写、任意设备节点 FD 或任意内核参数接口。
- 每个 API 验证 caller UID、签名证书、权限、VM owner 和请求参数。
- Host Service 负责路径规范化、镜像校验、配额、生命周期和崩溃回收。
- SELinux 规则只授予所需对象和 ioctl；不使用 permissive。
- Host Service 协议要有版本协商、超时、取消、幂等性和审计记录。

### Level C — Cooperative Host

**目标：** 设备已经具备 Hypervisor，但普通 APK 没有直接接口。需要设备所有者、ROM 维护者或 OEM 合作提供一个被授权的 Host Service / 系统集成接口。

与 Level B 的区别：
- Level B 是 OEM/ROM 产品正式预装和支持的完整集成路径。
- Level C 是合作/定制 ROM/实验性系统管理员集成路径，支持范围有限，设备特定，可能需要用户自行安装或启用受信任的系统组件。
- 没有获得授权前，APK 不可访问受限节点；不能用 Hook、ptrace、SELinux 绕过或隐藏进程来冒充已获授权。
- Level C 必须展示“需要合作 Host/系统组件”，不应显示为纯 APK 即可运行。

### Level D — Userspace Compatibility

**目标：** 没有可用的 VM 创建接口时，提供降级的用户态兼容能力。

可以提供：
- ROM/GSI 解包、分区解析、AVB/VINTF 检查；
- ext4/EROFS/F2FS 镜像只读分析和文件浏览；
- boot image、ramdisk、DTB、property、init 脚本解析；
- 用户态工具、容器化的非特权任务（受 Android namespace/SELinux 限制）；
- 部分用户态模拟组件或开发工具；
- GSI 工件准备、配置生成和兼容性报告。

不得宣称：
- 已运行 Guest Linux Kernel；
- 已创建硬件隔离 VM；
- 已完整启动 Android GSI；
- Guest 与 Host 具有 Hypervisor 级安全隔离。

UI 必须显示“Userspace Compatibility / 非完整虚拟机”，并说明缺失的是 Hypervisor、Host Service、权限还是 Guest boot contract。

### 5.1 能力分级判定矩阵

| 检测结果 | 分级 | 允许动作 |
|---|---|---|
| 正式 AVF API 可用且目标 VM 类型获准 | A | AVF backend |
| 可访问 KVM/Gunyah/GZVM 正式接口且 VM smoke test 通过 | A | 对应原生 backend |
| Hypervisor 可用但 APK 无权限，OEM Host Service 正式集成 | B | Host Service Binder API |
| Hypervisor 可用但需合作 ROM/管理员提供授权服务 | C | 授权后通过服务运行 |
| 无可用 VM 接口 | D | 镜像分析/用户态兼容，不启动完整 GSI |

设备能力探测分成三层：
1. **Presence**：节点、服务、feature、内核配置是否存在。
2. **Access**：当前 UID 是否有权访问，SELinux 是否允许，API 是否获准。
3. **Functional**：最小 VM 创建、Guest RAM、vCPU、console、IRQ/timer 和 Guest boot smoke test 是否成功。

只有 Functional 通过才可报告 Native VM Ready。不能仅凭设备节点存在或 Root 状态升档。

## 6. 三条产品实现方案

### 方案 A：设备已有可用 AVF
- Client 通过 Android 正式 AVF API / 服务接入。
- 复用设备支持的 VM 类型、镜像格式、资源与安全约束。
- 明确区分 Protected VM、非 Protected VM、Microdroid 与完整 Android GSI 的支持差异。
- 如果平台只支持 Microdroid 或特定 payload，不可把它描述为通用 GSI。
- 不复制或绕过 AVF 内部权限机制。

### 方案 B：OEM 预装 ZeroDroid Host Service
- OEM/ROM 集成 Host Service、VMM、backend、SELinux policy、权限和系统签名。
- Client 通过稳定 Binder API 管理 VM。
- Host Service 独立管理 VM 资源、镜像、快照、网络、显示和输入通道。
- 系统升级时按 Android release/KMI/vendor ABI 维护兼容矩阵。
- 推荐作为需要广泛设备支持和稳定产品体验时的主要合作路线。

### 方案 C：直接 KVM/Gunyah/GZVM Backend
- 在 Native VMM 内提供独立 backend。
- 仅当运行环境正式允许当前进程访问相应 UAPI 时直接使用。
- KVM backend 使用 Linux KVM UAPI。
- Gunyah backend 使用 Gunyah 自己的 UAPI、Resource Manager 和 firmware contract。
- GZVM backend 使用 GenieZone 自己的 UAPI、驱动和 firmware contract。
- 统一 backend capability model，但绝不把 Gunyah/GZVM ioctl 翻译成 KVM ioctl。
- 若权限不允许，转到 B/C 合作服务，不做权限绕过。

## 7. Hook、拦截与虚拟化隔离策略

Hook 只用于兼容性、观测和虚拟设备边界，不是安全边界，也不能取代 Hypervisor。

### 7.1 可接受的拦截点
- Guest 侧：在 Guest Kernel/虚拟设备驱动中实现 VirtIO、虚拟传感器、虚拟电池、虚拟显示等设备接口。
- VMM 侧：对 Guest 设备访问进行设备模型分发、寄存器/队列校验、内存范围校验和错误注入。
- Host Service 侧：拦截并校验客户端 VM 管理请求，进行 caller identity、资源配额和生命周期策略检查。
- ROM 导入侧：拦截镜像解析中的不支持分区、异常尺寸、压缩炸弹、恶意文件系统和无效 AVB/VINTF。
- 诊断侧：通过正式 trace/debug interface 观测 VM exit、设备事件和性能数据。

### 7.2 不应作为方案的 Hook
- Hook 系统安全检查、伪造 SELinux 权限或隐藏受限设备节点。
- Hook /dev/kvm、Gunyah、GZVM 的 ioctl 返回值来假装 VM 创建成功。
- 将 Host 进程或 Host Binder context 伪装成 Guest。
- 拦截并吞掉内核错误、Hypervisor fault 或安全拒绝。
- 在普通 APK 中注入系统进程以绕过 signature permission。
- 将 ptrace、LD_PRELOAD、inline hook 或 Zygote 注入当作免 Root 虚拟化的基础。

这些做法不会创建真正的 VM 隔离，反而会产生虚假的能力状态和安全缺陷。

### 7.3 真正的隔离机制
- CPU：Hypervisor 管理 Guest vCPU 执行与异常陷入。
- Memory：Stage-2 translation、GPA→HPA 映射、memory slot 生命周期、共享内存显式授权。
- IRQ：虚拟 GIC、虚拟定时器和中断注入。
- DMA：IOMMU/SMMU 限制 DMA；未经隔离、复位和中断控制验证的设备禁止直通。
- Storage：Guest 使用独立虚拟块设备；基础镜像只读，每台 VM 使用独立 CoW overlay/userdata。
- Network：默认使用虚拟网卡/NAT/受控转发，不桥接宿主敏感网络。
- Binder：Guest Binder 与 Host Binder 完全分域。
- Process：Host VMM 使用独立 UID/domain、最小 capability、文件描述符白名单和 seccomp（适用时）。
- Lifecycle：VM stop/destroy 后释放 vCPU、内存、IRQ、FD、共享缓冲区和临时文件。

## 8. Native VMM 内部架构

建议模块：
- vm-core：VM 状态机、生命周期、错误模型。
- hypervisor-api：统一能力模型和 backend SPI。
- backend-kvm、backend-gunyah、backend-gzvm、backend-avf：各自原生适配。
- guest-memory：GPA layout、memory slots、共享内存和回收。
- vcpu：vCPU thread、调度、退出原因和停止协议。
- interrupt-controller：GIC/VGIC、timer 和 IRQ routing。
- device-model：VirtIO console/block/net/rng/input/gpu/audio。
- image-manager：boot/vendor_boot、kernel、DTB、ramdisk、super/dynamic partitions。
- storage：只读 base image、CoW overlay、userdata、快照。
- display：frame transport、damage tracking、buffer lifecycle。
- input：触摸、键盘、鼠标、旋转和输入映射。
- network：虚拟网卡、NAT、端口映射和隔离策略。
- diagnostics：日志、trace、crash report、性能计数器和兼容性报告。

统一 backend capability 至少包含：
- backend kind / API version；
- VM type / protected mode；
- supported guest architecture；
- max vCPU / memory / page size；
- interrupt controller / timer support；
- memory sharing model；
- device assignment capability；
- snapshot/migration capability（若支持）；
- permission and policy status。

统一错误码：BackendUnavailable、NodeMissing、PermissionDenied、PolicyDenied、AbiMismatch、FirmwareUnavailable、El2Unavailable、UnsupportedGuestType、UnsupportedPageSize、ResourceExhausted、VmCreateFailed、VcpuCreateFailed、GuestBootFailed、DeviceModelFault。

## 9. GSI 导入和启动完整流程

### 9.1 ROM/GSI 导入
1. 读取文件格式、大小、压缩格式和校验和。
2. 解析 super.img、system/vendor/product/system_ext/odm、boot/vendor_boot/init_boot、vbmeta、dtbo 等。
3. 识别动态分区 metadata、AVB chain、rollback 信息和文件系统。
4. 解析 build fingerprint、SDK、ABI、VNDK、VINTF manifest/matrix、HAL 依赖。
5. 检查 GSI 与目标 Guest Kernel/虚拟设备 contract 是否匹配。
6. 不满足时给出具体原因，禁止“强行导入成功”的假状态。

### 9.2 VM 创建
1. 选择 Level A/B/C backend。
2. 验证 VM capability 和权限。
3. 生成 Guest memory map、vCPU topology、GIC/timer、DTB。
4. 创建独立只读基础分区和 per-VM CoW overlay。
5. 初始化 VirtIO block/console/rng/net。
6. 创建 VM、Guest RAM、vCPU、IRQ/timer。
7. 装载 Guest Kernel、DTB、ramdisk、bootconfig。
8. 启动 vCPU，采集 early console 和退出原因。

### 9.3 Android 启动阶段
```text
VM create
 -> Guest kernel entry
 -> early console / memory / CPU / GIC / timer
 -> initramfs
 -> first-stage init
 -> mount logical partitions
 -> dm-verity / AVB policy (according to image contract)
 -> SELinux
 -> second-stage init
 -> Guest Binder / servicemanager
 -> zygote
 -> system_server
 -> SurfaceFlinger
 -> Launcher
 -> input / storage / network / audio / graphics validation
```

“完整 GSI 可运行”必须达到 Launcher，并通过显示、输入、存储、网络和重启持久性测试。仅 kernel boot 或 init 启动不能标记为完整运行。

## 10. 图形与交互显示架构

分层实现，避免把图形 API 当作虚拟化本身：
- 第一阶段：virtio-console 日志与无图形 Guest boot。
- 第二阶段：Guest framebuffer / VirtIO GPU 或可验证的显示缓冲传输。
- 第三阶段：Host Display Renderer 支持原生 GLES、ANGLE、Vulkan（按设备能力）以及软件 fallback。
- 第四阶段：输入事件通过虚拟 input 设备注入 Guest。
- 第五阶段：旋转、DPI、分辨率、帧率、剪贴板等受控同步。

ANGLE 是图形 API 翻译/兼容层，不提供 CPU/内存虚拟化，不替代 Hypervisor。Native GLES 应作为独立 renderer option；不能假定所有 GPU/驱动均支持相同扩展。软件渲染仅作为性能有限的 fallback。

## 11. 安全模型

威胁面：
- 恶意/损坏 GSI、boot image、文件系统和动态分区 metadata；
- Guest 内核与 Guest 应用；
- 恶意 Host Client 调用；
- VMM 设备模型解析错误；
- Guest DMA/shared memory 越界；
- VM 生命周期中断、崩溃和资源泄漏。

防护：
- 镜像解析放入受限进程，限制 CPU、内存、文件尺寸和解压比。
- 对所有 Guest 地址、队列长度、descriptor chain、寄存器偏移和 DMA buffer 做边界校验。
- 共享内存采用显式 allowlist 和生命周期引用计数。
- Host Service 最小权限，SELinux enforcing，拒绝默认。
- VMM 使用 Rust 或内存安全边界封装高风险解析器；C/C++ 模块启用 sanitizers/fuzzing。
- 设备直通默认关闭，只有 IOMMU group、reset、IRQ remapping 和错误恢复经过验证才开放。
- VM 删除时验证所有资源均回收。
- 不把 Hook 或应用层检测隐藏作为隔离或安全措施。

## 12. 性能与资源管理

- vCPU 数量受设备 CPU topology、热预算和后台调度策略限制。
- Guest RAM 必须受 Host 可用内存、low-memory killer 和压力水位约束。
- 存储采用只读 base + CoW，避免每个 VM 复制整套 GSI。
- 对 Guest page size 与 Host page size 做显式兼容检查（4K/16K）。
- 显示优先共享缓冲/零拷贝路径，但必须验证 buffer ownership、fence 和同步语义。
- 记录 boot time、vCPU exit rate、memory pressure、frame latency、thermal throttling 和 IO throughput。
- OOM、Host 低内存、温控降频时按策略暂停/停止 Guest，不能破坏宿主稳定性。

## 13. 设备兼容性 Profile

每台设备记录：
- manufacturer、model、codename、SoC、Android build fingerprint；
- ABI、kernel release、ACK/GKI branch、KMI generation；
- boot header version、boot/vendor_boot/init_boot、DTB/DTBO、vbmeta；
- vendor_dlkm/system_dlkm、模块签名和加载顺序；
- EL2/Hypervisor owner、firmware、KVM/Gunyah/GZVM driver/UAPI；
- AVF service/API availability 和允许的 VM type；
- IOMMU/SMMU、GIC、CPU topology、RAM、page size；
- GPU、display、thermal/power 能力；
- 实测 VM/vCPU/memory/IRQ/Guest boot 结果。

Profile 状态：
- D0 Unknown：未完成能力采集。
- D1 Analysis Only：仅能解析镜像。
- D2 API Present：接口存在但权限/功能未验证。
- D3 API Accessible：当前主体可调用正式接口。
- D4 VM Smoke Tested：VM、RAM、vCPU、console、IRQ/timer 通过。
- D5 Android Guest Booted：Guest Kernel 和 Android init 通过。
- D6 Interactive GSI：Launcher、图形、输入、存储、网络通过。

## 14. 构建、源码与目录

ACK/GKI 官方源码由 manifest + Repo 同步，使用对应分支 Kleaf/Bazel 构建。初期基线：
- Host：`common-android16-6.12`
- Guest：`common-android16-6.12` 独立配置
- Android 17 / 6.18：独立升级验证，不混用 KMI 结论。

建议工程目录：
```text
kernel/
  ack/                         # 完整 Repo checkout（workflow artifact）
  host-gki/
    configs/
    fragments/
    patches/
    devices/
    scripts/
  guest-kernel/
    configs/
    fragments/
    patches/
    dts/
    scripts/
  manifest/
  source-lock/
  references/
native/
  vmm/
    vm-core/
    hypervisor-api/
    backend-avf/
    backend-kvm/
    backend-gunyah/
    backend-gzvm/
    guest-memory/
    vcpu/
    interrupt-controller/
    device-model/
    image-manager/
    storage/
    diagnostics/
host-service/
  binder-api/
  daemon/
  sepolicy/
app/
  import/
  device-capabilities/
  vm-wizard/
  vm-control/
  display/
  settings/
guest/
  profiles/
  images/
  dtb/
  boot/
docs/
  architecture/
  development/
```

完整 ACK 上游源码不直接进入普通 Git 历史；使用 Actions artifact、受控镜像或外部缓存保存。仓库提交 manifest、patch、config、脚本和 lock 文件。

## 15. CI/CD 与自动化验证

工作流建议：
- sync-ack-gki-kernels.yml：完整 ACK/GKI Repo sync 和 revision lock。
- host-gki-config-audit.yml：Host config fragments、KMI 和设备适配审计。
- host-gki-build.yml：Host GKI Kleaf build。
- guest-kernel-build.yml：Guest Kernel build。
- kernel-abi-check.yml：KMI/ABI diff。
- vmm-native-build.yml：VMM 与 backend 编译。
- vmm-backend-contract-tests.yml：backend capability/error contract。
- guest-boot-smoke.yml：Guest kernel、initramfs、console boot。
- gsi-image-validation.yml：分区、AVB、VINTF、文件系统检查。
- device-vm-integration.yml：授权真机 VM smoke tests；不得在普通 CI 自动刷写设备。

产物必须包含 source SHA、manifest lock、toolchain、config hash、KMI report、artifact SHA-256、测试报告和设备 profile。

## 16. 分阶段路线图

### Phase 0 — Source & contract baseline
- 完成 ACK manifest checkout 和锁定。
- 明确 Host/Guest 工程边界、Binder 双域和 Guest virtual hardware contract。
- 收集至少一台 AVF 设备、一台 KVM/Gunyah/GZVM 设备或模拟测试环境作为正样本；无能力设备作为负样本。
- 交付：manifest lock、device profile schema、Guest boot contract。

### Phase 1 — Host GKI audit/build
- 审核设备现有 Host GKI，不先做通用刷机镜像。
- 建立 Kconfig fragments、KMI 检查、vendor module/boot chain 矩阵。
- 构建可复现 Host image/module artifacts。
- 交付：Host build、KMI report、设备启动兼容报告。

### Phase 2 — Guest Kernel build
- 配置 Guest Binder、VirtIO、文件系统、GIC/timer、DTB。
- 建立 Guest image 与 initramfs。
- 交付：可启动 Guest Linux console。

### Phase 3 — Backend bring-up
- 先选一条实际可用路径作为首个 backend（优先设备正式支持的 AVF 或 KVM）。
- 通过功能测试后，再实现 Gunyah/GZVM 独立 backend。
- 交付：VM create、RAM、vCPU、IRQ/timer、console smoke test。

### Phase 4 — Host Service / permission integration
- OEM/ROM 集成 Host Service、Binder API、SELinux 和签名权限。
- 建立客户端鉴权、配额、审计、崩溃恢复。
- 交付：无 Root APK 经正式服务控制 VM。

### Phase 5 — Android GSI boot
- ROM/GSI 分区解析、Guest DTB/ramdisk/VINTF contract。
- first-stage init、动态分区、Guest Binder、zygote、system_server。
- 交付：Guest Android Launcher。

### Phase 6 — Graphics & peripheral
- VirtIO display/GPU、Native GLES、ANGLE、Vulkan/software renderer 评估。
- input、audio、network、clipboard、rotation。
- 交付：交互式 GSI。

### Phase 7 — Device matrix & product hardening
- 多厂商 SoC/Hypervisor 适配。
- 热管理、内存压力、快照/恢复、长时间稳定性。
- fuzz、sanitizer、SELinux audit、资源回收测试。
- 交付：分级设备兼容矩阵和正式产品质量门槛。

## 17. 验收标准

### 免 Root 成立
- 普通 APK 不需要 Root；
- VM 操作由设备正式开放的 AVF API 或 OEM/ROM Host Service 完成；
- 无隐藏权限绕过、无伪造 ioctl、无任意系统进程注入；
- Host Service/API 的身份鉴别、权限和 SELinux 经过测试。

### 真正 VM 成立
- Hypervisor backend 创建 VM 成功；
- Guest RAM、vCPU、IRQ、timer 和 console 正常；
- Guest Kernel 在隔离的 Guest execution context 执行；
- Host/Guest Binder 不混用；
- VM stop/destroy 后所有资源释放。

### 完整 GSI 成立
- Guest init、dynamic partitions、SELinux、servicemanager、zygote、system_server 正常；
- SurfaceFlinger/Launcher 可用；
- 输入、存储、网络、重启持久性通过；
- 长时间运行、低内存、异常退出和恢复测试通过。

### Level D 成立
- 明确显示兼容模式；
- 镜像分析和用户态功能可用；
- 不报告完整 VM 或 Android GSI 已启动。

## 18. 风险与明确不承诺事项

- Root 不会凭空创造 EL2、KVM、Gunyah/GZVM 驱动或 Hypervisor firmware。
- 设备节点存在不代表当前进程有访问权限，也不代表 UAPI 可用。
- AVF 不自动等于通用 Android GSI 虚拟机。
- 通用 GKI Image 不等于可在任意设备启动的完整宿主固件。
- Hook 不能构造 Hypervisor 隔离，也不能替代 Stage-2、IOMMU 或 SELinux。
- GSI 能否启动取决于 Guest Kernel、DTB、分区、VINTF/HAL 和虚拟硬件 contract 的匹配。
- 某一台设备成功不能推导所有 ARM64 手机都支持；必须按设备 profile 实测。

## 19. 决策建议

1. 以双内核 ACK/GKI + Native VMM 为长期工程主线。
2. 产品先实现 Level A 探测和 AVF/KVM 中一个真实 backend 的端到端 smoke test。
3. 需要广泛免 Root 产品能力时，将 Level B OEM Host Service 作为主要商业/系统集成路线。
4. Level C 面向合作 ROM 和设备维护者。
5. Level D 作为诚实的兼容降级，不宣传为完整虚拟机。
6. Gunyah/GZVM 作为独立 backend，待设备 UAPI、firmware 和权限资料验证后逐平台推进。
7. 不将 APK Hook、权限隐藏、伪造 ioctl 或 SELinux 绕过作为免 Root 方案。
