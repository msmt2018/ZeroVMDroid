# ZeroVMDroid 免 Root 双路线技术方案

> 文档状态：架构设计与可行性边界  
> 适用范围：Android 手机端、免 Root 应用沙盒、ROM/GSI 导入与运行实验  
> 两条主路线：A. 用户态 Binder + 容器隔离（含共享宿主内核与内置独立 Guest Kernel 两种执行形态）；B. Pure User-space Backend（QEMU TCG + 独立 Guest Kernel）  
> 权限补充：ADB / Shizuku Shell 授权桥接，不作为第三种虚拟化引擎。

---

## 1. 目标、范围与结论

ZeroVMDroid 需要在普通 Android 手机上研究两种不依赖 Root 的运行形态：

- **路线 A：User-space Binder + Container Runtime**。包含两种执行形态：A1 共享宿主 Linux Kernel 的用户态容器；A2 使用项目内置 Guest Kernel Runtime/VMM 启动独立内核和完整 GSI 启动链。A2 必须具备真实 vCPU 执行、Guest 内存、异常/中断和虚拟设备能力，不能由 Binder socket 或 Hook 单独替代。
- **路线 B：Pure User-space Backend（QEMU TCG）**。在普通应用进程中运行 QEMU TCG，模拟 Guest CPU、内存管理和虚拟设备，启动独立 Guest Kernel，再启动 GSI。它不要求宿主 KVM；也可作为 A2 的一种软件执行后端。仍受 Android 应用沙盒、CPU 性能、内存和图形接口限制。
- **权限桥接：Shizuku / ADB Shell**。用户通过 Android 无线调试或 USB ADB 明确授权后，可让受控服务以 Shell UID 执行允许的系统操作。它不是 Root，也不自动获得任意内核接口权限，更不应依赖未披露的系统漏洞。

两条主路线解决的问题不同，不能用单一性能指标比较：

| 维度 | 路线 A1：共享内核容器 | 路线 A2：内置独立内核引擎 | 路线 B：QEMU TCG |
|---|---|---|---|
| Guest Kernel | 不运行独立 Guest Kernel，共享 Host Kernel | 运行独立 Guest Kernel | 运行独立 Guest Kernel |
| CPU 执行 | 同架构用户态指令由宿主 CPU 原生执行 | 可插拔 VMM：设备许可时走 AVF/KVM；否则必须有软件 CPU 模拟器 | QEMU TCG 翻译/执行 Guest CPU 指令 |
| 内核隔离 | 无独立内核边界，主要是进程/文件/IPC 逻辑隔离 | 独立 Guest 内核与虚拟设备边界；隔离强度取决于 VMM 与 Host 安全边界 | 独立 Guest 内核与虚拟硬件边界；仍需正确配置 VMM 沙盒 |
| 原版 GSI | 不能原样启动；需要用户空间拆分、适配和服务替代 | Guest Kernel、ramdisk、vendor、DTB、设备模型和启动参数匹配时可尝试完整启动 | Guest Kernel、ramdisk、vendor、设备模型和启动参数匹配时可尝试完整启动 |
| Binder | 使用宿主 Binder 或有限兼容代理 | Guest Kernel 提供自己的 Binder 驱动 | Guest Kernel 提供自己的 Binder 驱动 |
| HAL / 驱动 | 需要宿主代理、虚拟服务或明确禁用 | 需要 Guest 虚拟设备与对应 Guest HAL/驱动 | 需要 Guest 虚拟设备与对应 Guest HAL/驱动 |
| 资源开销 | 通常较低，但兼容层和多进程服务仍有成本 | 取决于硬件加速或软件模拟；完整 Guest 仍有内存/设备开销 | 较高；CPU 仿真、Guest 内存和设备模型均消耗资源 |
| 适用目标 | 应用/Framework 级隔离运行、兼容性实验 | 无 QEMU 依赖的独立 Guest 系统运行；可插拔硬件/软件执行后端 | 纯用户态软件模拟、完整 Guest 启动与内核实验 |

**不可承诺：** 任意 GSI、任意 Android 版本、任意 ARM 手机都能在免 Root 下运行。镜像“可解析”、用户空间“可执行”和完整 Android Guest“可启动”是三个不同验收等级。

## 2. 总体架构

```text
                       ZeroVMDroid App
                              |
                 ROM Import / Image Analyzer
                              |
                Host Capability & Permission Probe
                              |
                    Runtime Backend Router
                       /              \
                      /                \
       A. User-space Container       B. QEMU TCG
       shared Host Kernel            independent Guest Kernel
              |                              |
       ELF / Bionic loader             Guest CPU / SoftMMU
       Library compatibility           Virtual machine devices
       IPC / Binder bridge              Guest Binder driver
       Filesystem view                  Guest init + GSI
              \                              /
               \                            /
                 Storage / Display / Input
                    Network / Audio / IPC
                              |
                    Kotlin Compose UI
```

建议把权限代理独立于 Runtime Backend：Shizuku/ADB Shell 只提供经过授权的宿主操作能力，不决定 Guest 是容器还是完整 VM。

## 3. 路线 A：用户态 Binder + 容器隔离（无 QEMU）

### 3.1 定义与运行模型

路线 A 不是单一的共享内核容器，而是一个用户态运行时产品族，包含 A1 和 A2 两种执行形态。**A1** 不启动第二个 Linux 内核：宿主 Android 内核负责进程调度、虚拟内存、文件描述符、Binder 驱动和安全策略；ZeroVMDroid 在应用私有目录中准备 Guest 用户空间文件树，并通过受控 loader、兼容库、IPC 代理和资源桥接运行选定的程序或服务。**A2** 则由项目内置的 Guest Kernel Runtime/VMM 启动独立内核，具体边界见 3.1.1。

其更准确的定位是：

- Android 用户空间兼容运行时；
- 进程级隔离与文件系统视图；
- 有限的 Framework/服务模拟；
- 面向指定 Android 版本和目标应用的兼容性容器。

它不是“把 GSI 镜像挂载后就能运行完整 Android”。GSI 的 init、zygote、servicemanager、system_server、SurfaceFlinger 等组件对内核接口、Binder 驱动、SELinux、属性服务、HAL、设备节点和启动时序有大量依赖。单纯提供目录重定向和一个 Binder socket 无法满足这些契约。

### 3.1.1 A2：内置独立 Guest Kernel Runtime

A2 是路线 A 必须具备的第二种执行形态：应用内置完整的 Guest Kernel 启动与设备运行引擎，使处理后的 GSI 不再依赖宿主 Android 的 Framework/Binder 服务栈。Guest Kernel 在自己的虚拟 CPU/执行环境中启动，Guest Binder 驱动、Guest init、zygote、system_server 和 Guest HAL 均属于 Guest 边界。

**A2 必须具备的内核执行能力：**

- Guest CPU 上下文：寄存器、异常级别语义、原子指令、定时器和中断；
- Guest 内存管理：独立 Guest RAM、地址转换、页表/TLB 语义和内存访问保护；
- 启动工件加载：Kernel Image、DTB、initramfs/vendor ramdisk、bootconfig/cmdline；
- 虚拟设备模型：virtio-blk、console、net、input，后续再扩展 GPU/audio/vsock；
- Guest 启动顺序：boot handoff → Guest Kernel → first-stage init → 分区/逻辑分区挂载 → second-stage init → servicemanager → zygote → system_server → SurfaceFlinger/系统服务；
- Guest Binder：由 Guest Kernel 中的 Binder 驱动提供 `/dev/binder`、`/dev/hwbinder`、`/dev/vndbinder` 等接口，不能把 Host Binder socket 伪装成 Guest 内核驱动；
- 独立 userdata 与 CoW 磁盘层，确保原始 GSI 只读且每个 Guest 实例状态分离。

**A2 的执行后端是可插拔的，必须区分：**

1. **硬件辅助后端**：目标设备确实开放且应用获准使用 AVF/KVM 时，使用受支持的 VMM/接口执行 Guest Kernel。Shizuku Shell 权限本身不保证能访问 `/dev/kvm`、AVF 私有服务或 EL2。
2. **内置软件执行后端（非 QEMU 实现）**：如果产品要求不依赖宿主 KVM/AVF，则必须内置自己的 CPU 模拟/动态二进制翻译、SoftMMU、异常/中断和虚拟设备实现。可以是项目自研引擎或其他非 QEMU 实现；“不使用 QEMU”不等于“不需要 CPU 模拟器”。
3. **QEMU TCG 后端**：属于路线 B 的明确实现选项，也可以作为 A2 的可选执行插件复用，但项目不能把 QEMU 依赖隐去或将其描述为无 QEMU 引擎。

A2 与 A1 共用 ROM/GSI 导入、分区解析、镜像校验、Guest profile、CoW、日志、权限代理和设备桥接 API；但 A2 不复用 A1 的用户态 Binder 模拟来启动 Guest Kernel。两者的 Binder 角色不同：A1 是有限的用户态 IPC/Binder 兼容层，A2 是 Guest Kernel 内真实 Binder 驱动。

**完整 GSI 启动流水线：**

```text
ROM/GSI import
  → archive/sparse/payload/super 解包与分区识别
  → system/vendor/product/system_ext + boot/vendor_boot/init_boot/vbmeta 关联
  → 文件系统与 AVB 元数据分析
  → 选择匹配的 Guest Kernel + DTB + ramdisk + virtual-device profile
  → 创建只读 backing images + 独立 userdata/CoW overlay
  → 初始化 Guest RAM / vCPU / interrupt / timer / virtio devices
  → 加载 Kernel + DTB + ramdisk + bootconfig/cmdline
  → Guest Kernel early boot
  → first-stage init / fstab / logical partitions
  → second-stage init / SELinux / property service
  → servicemanager / hwservicemanager / vndservicemanager
  → zygote / system_server / SurfaceFlinger / HAL services
  → Android Guest READY
```

启动阶段必须逐项记录串口日志、panic、挂载结果、Binder 驱动状态、服务启动状态和超时原因。`system.img` 单独存在不足以证明能够启动；Guest Kernel、ramdisk、vendor、DTB、内核配置和虚拟设备必须形成匹配组合。

### 3.2 Binder 兼容层的真实边界

Android Binder 不只是消息队列。内核 Binder 驱动还负责：

- 进程、线程和 Binder node/handle 的生命周期；
- `BINDER_WRITE_READ` 命令流与线程事务调度；
- Binder 对象、引用计数、死亡通知和异步事务；
- `mmap` 映射、事务缓冲区分配与回收；
- FD 对象传递及接收端 FD 安装；
- 安全上下文、凭据、优先级继承及相关内核协作。

因此，`AF_UNIX` socket 的 FD 不能直接冒充 `/dev/binder`：对 socket FD 调用 `BINDER_WRITE_READ` 不会自动进入 Binder 事务语义。一个用户态 Binder 实现必须提供与目标客户端 ABI 相容的完整代理层，或修改/包装目标进程的 Binder 客户端库，让其调用自定义 IPC 协议。前者工程量很大，后者只能覆盖被控制且可适配的进程。

**推荐的渐进实现，不建议第一版重写完整 Binder 内核驱动：**

1. 先让容器内自有组件使用明确的 Unix Domain Socket RPC；
2. 为少数目标服务提供稳定的 API/IDL 代理；
3. 对必须使用 Android Binder 的组件，优先评估复用宿主可访问的 Binder 设备与独立服务上下文是否可行；
4. 若确实需要用户态 Binder 兼容实现，先限定协议子集、客户端版本和对象类型，逐项测试，不宣称全量兼容；
5. 将 Guest 内部服务与 Host 服务分开，默认不把宿主 system_server 的全部服务暴露给容器。

### 3.3 进程、文件系统和运行时组件

建议拆成以下模块：

| 模块 | 主要职责 | 实现边界 |
|---|---|---|
| ContainerSupervisor | 创建/停止容器进程组、状态和资源统计 | 只能管理应用拥有或获授权的进程 |
| RootfsView | Guest 文件树、只读基础层、可写数据层 | 普通 APK 不能任意 mount/chroot；采用私有目录和 loader 路径映射 |
| ElfLoader | ELF class、machine、ABI、动态依赖检查 | 先支持与宿主 ISA 相同的用户态 ABI |
| BionicCompat | 处理目标 Bionic/动态链接器依赖差异 | 不等同于完整 Android libc/kernel ABI |
| LibraryShim | 受控符号包装、API 适配、调用代理 | 只对自有/明确纳管进程启用 |
| SyscallCompat | 记录不支持的系统调用并给出替代路径 | 不伪造特权系统调用成功 |
| IpcBridge | 自定义 RPC、FD 传递和服务代理 | 只暴露白名单服务 |
| BinderCompat | 目标 Binder 客户端兼容层/有限协议实现 | 明确支持的 ioctl、对象和客户端版本 |
| AshmemCompat | 共享内存兼容与 memfd 适配 | memfd 不是所有旧 ashmem 用法的完全替代 |
| PropertyService | Guest 属性命名空间和只读属性视图 | 不修改宿主系统属性 |
| DeviceBridge | 输入、剪贴板、网络、音频等授权桥接 | 每项能力单独授权和审计 |
| ContainerDiagnostics | 进程、崩溃、系统调用和兼容性日志 | 日志脱敏，不收集无关宿主数据 |

### 3.4 文件系统视图和 CoW

推荐采用“只读基础镜像 + 应用私有可写层”的数据模型：

- 导入的 GSI/ROM 保留原始字节和 SHA-256；
- 解析阶段只读访问，记录分区和文件元数据；
- 只有明确支持容器化的目录才物化为 rootfs 文件树；
- Guest 可写状态放入独立数据目录或文件级 overlay；
- 快照、回滚和多实例通过独立数据层实现。

注意：Linux OverlayFS 需要 mount 权限和内核支持。普通 APK 不能因为拥有应用私有目录就自动创建 OverlayFS 挂载。无 Root 模式应使用用户态文件视图、复制/硬链接策略（谨慎处理链接语义）或应用管理的分层存储，而不能把 OverlayFS 描述为必然可用。

### 3.5 PRoot、ptrace、seccomp 与 Hook 的适用性

- **PRoot/ptrace**：可以在受限条件下对被跟踪进程的部分路径和系统调用进行用户态重定向，但有明显性能开销；受 Android SELinux、ptrace 限制、目标进程关系和系统版本影响。它不是通用容器内核，也不能可靠地把所有 mount、namespace、设备驱动操作变成成功。
- **seccomp-bpf**：主要用于限制系统调用。过滤器不能凭空实现文件系统、Binder 或特权内核服务；`SECCOMP_RET_TRACE` 还需要配套 ptracer 与相应权限。
- **LD_PRELOAD / PLT-GOT Hook**：只覆盖动态链接并经过相应符号入口的调用；静态链接、直接系统调用、隐藏符号、内联实现和不同 linker namespace 都可能绕过。Android linker namespace 与 SELinux 也限制注入和库加载。
- **Inline Hook**：有架构、指令重定位、代码页权限、版本和完整性风险；不应作为跨所有 Android 版本的基础机制。
- **路径重定向**：需要正确处理 dirfd、相对路径、符号链接、权限位、竞态和文件描述符继承。仅比较字符串是否等于 `/dev/binder` 不够。

项目应优先使用自有 loader、显式 API shim 和 RPC 边界，而不是依赖对宿主系统进程的注入或隐蔽 Hook。

### 3.6 Ashmem、memfd 与图形缓冲区

现代内核上的 `memfd_create` 可用于创建匿名内存文件并通过 Unix socket 的 `SCM_RIGHTS` 传递 FD，但它不等于完整 ashmem ABI，也不自动替代 Android GraphicBuffer、DMA-BUF、gralloc、同步 fence 或 GPU 驱动接口。

路线 A 的第一阶段建议只支持普通共享内存缓冲区和自有协议；对 GraphicBuffer、DMA-BUF、硬件 fence 与 SurfaceFlinger 集成单独列为高难度研究项。不要将“memfd 可用”描述成 SurfaceFlinger 已经可运行。

### 3.7 GSI 适配策略

不建议直接启动未经修改的 GSI first-stage init。应建立“容器目标配置”：

- 从 system/product/system_ext 中挑选可运行的用户态二进制、资源和框架组件；
- 分析 init rc、fstab、属性和服务依赖，但默认不执行来自 ROM 的宿主命令；
- 明确替换或禁用依赖真实块设备、内核模块、uevent、HAL、SELinux domain、设备节点的服务；
- 提供容器自己的属性服务、服务目录、网络配置和数据目录；
- 对无法满足的服务报告“不支持”，而不是伪造成功；
- 以指定系统服务/应用能启动作为阶段验收，不把“完整 GSI 启动”作为路线 A 的承诺。

### 3.8 路线 A 的优势、限制与验收

**优势：** 无 CPU 指令仿真开销；同架构用户态程序可原生执行；基础存储和进程开销较低；可针对具体应用/服务逐步扩展。

**限制：** 共享 Host Kernel；Android Framework 对内核和 Binder 的依赖复杂；没有独立 Guest 驱动、内核模块和网络栈；跨 Android 大版本运行受 Host Kernel/Bionic/SELinux 影响；逻辑隔离强度低于正确配置的硬件虚拟机。

验收至少包括：

- 目标 ELF 与依赖解析正确；
- rootfs 路径不能逃逸应用私有目录；
- 容器进程不能访问未授权宿主文件和服务；
- RPC/Binder 代理对支持的事务、FD 和错误路径有测试；
- 不支持系统调用明确失败，不伪造成功；
- 容器崩溃不影响宿主 UI；
- 能明确显示“共享宿主内核 / 非完整 VM”。

## 4. 路线 B：Pure User-space Backend（QEMU TCG + 独立内核）

### 4.1 定义与运行模型

路线 B 在应用进程或受控子进程中运行 QEMU TCG，模拟 Guest CPU 和虚拟硬件。Guest Kernel 运行在模拟出来的虚拟 CPU 上，Guest 的内存、设备、中断和启动流程由模拟器/VMM 管理。

典型启动链：

```text
Android Host App
  └── Native Runtime Process
       └── QEMU TCG
            ├── Guest CPU (AArch64 / other target)
            ├── TCG translated blocks
            ├── SoftMMU / Guest memory
            ├── virtual interrupt controller / timers
            ├── virtio-blk / net / console / input / GPU
            └── Guest boot
                 ├── Guest Kernel (Image)
                 ├── DTB
                 ├── initramfs / vendor ramdisk
                 ├── system.img (GSI)
                 ├── vendor.img
                 └── userdata image
```

TCG 是软件 CPU 仿真/动态翻译后端，不是“把 EL1 指令简单改写成 EL0 指令”。它需要维护 Guest CPU 状态、异常语义、地址转换、内存访问和虚拟设备行为。Guest Kernel 看到的是虚拟机器硬件，而不是直接运行在宿主 Linux 内核中。

### 4.2 组件边界

| 模块 | 职责 |
|---|---|
| TcgRuntime | 管理模拟器实例、线程、退出和信号 |
| GuestCpu | Guest ISA、寄存器、异常和指令语义 |
| TranslationCache | TCG 翻译块缓存和失效管理 |
| SoftMmu | Guest 虚拟地址/物理地址转换和访问权限 |
| MachineModel | 虚拟主板、时钟、中断控制器和总线 |
| BootLoader | 加载 Guest Kernel、DTB、initramfs 和启动参数 |
| VirtioBlock | 暴露 system/vendor/userdata 镜像 |
| VirtioNet | Guest 网络与 Host NAT/代理 |
| VirtioConsole | 串口、启动日志和调试控制台 |
| VirtioInput | 触摸、键盘和指针事件 |
| VirtioGpu | 图形命令/帧缓冲传输；需匹配 Guest 驱动和 Host renderer |
| VsockBridge | Guest/Host 受控通信（需双方驱动和设备支持） |
| SnapshotStore | 保存 VM 状态和 CoW 磁盘层；快照兼容性须绑定版本 |

### 4.3 Android NDK 集成

建议将 VMM 封装为独立 native runtime，而不是把所有逻辑放入 Kotlin：

- Kotlin/Compose：导入、配置、权限、VM 生命周期和 UI；
- JNI：传递配置、事件、日志和 Surface 生命周期；
- C/C++：模拟器核心、设备模型和图形桥接；
- Rust：镜像解析、manifest、资源管理和安全边界；
- Android NDK：按目标 ABI 构建 native 组件。

QEMU 的构建需要明确 target list、设备模型、TCG、加密/压缩库、线程和 Android 平台限制。不要预先承诺最终 so 只有某个固定 MB 数：实际体积取决于目标架构、设备模型、链接方式、符号裁剪和依赖；必须以 release 构建产物测量。

### 4.4 Guest 启动工件与 GSI 配套

单独的 system.img 通常不足以启动完整 Guest。至少需要核对：

- 与虚拟主板匹配的 Guest Kernel；
- DTB/设备树与启动参数；
- initramfs、boot/vendor_boot/init_boot 中的 ramdisk 内容；
- system、vendor、product、system_ext 等分区组合；
- fstab、动态分区布局和逻辑分区元数据；
- Guest Kernel 的 Binder、virtio、文件系统、网络、显示等驱动；
- Guest HAL 与虚拟设备实现；
- AVB/vbmeta 启动验证配置。

GSI 的 Treble 通用性不等于任意虚拟硬件兼容。需要建立虚拟设备 profile，并为每个 profile 维护 Guest Kernel、vendor 和驱动的兼容矩阵。

### 4.5 图形、音频和硬件加速

- **基础显示**：先实现串口启动、简单 framebuffer 或软件渲染，再接入 Android Surface。
- **VirtIO-GPU**：Guest 驱动、virtio-gpu 协议、Host renderer 必须匹配；只有 Host 端 ANGLE 并不能自动让 Guest SurfaceFlinger 获得可用 GPU。
- **gfxstream / virgl / Venus**：属于不同图形传输/虚拟 GPU 技术路径，需按 Guest 驱动、Host Vulkan/OpenGL 能力和协议版本评估，不能简单堆叠依赖。
- **ANGLE**：可作为 Host OpenGL ES 到 Host 图形 API 的翻译层之一，不是完整虚拟 GPU。
- **音视频**：先用 Guest 软件解码验证功能；之后再设计受控 Host MediaCodec 代理。H.264/H.265 库不会自动提供 Guest MediaCodec HAL。
- **传感器/摄像头/GPS**：通过显式 Host API 代理提供虚拟设备数据，逐项授权，不直接暴露宿主设备节点。

### 4.6 磁盘、快照与 CoW

- 原始 GSI/ROM 作为不可变 backing image；
- 每台 VM 使用独立可写 userdata；
- 需要系统分区写入时使用独立 overlay 或经过验证的差分块格式；
- 记录 backing image 哈希、差分层格式版本和 VM 配置；
- 删除快照前检查引用关系；
- 不把 QCOW2 与 OverlayFS 混为一谈：前者是虚拟块设备格式，后者是 Linux 文件系统挂载叠加机制；
- Android 普通 App 不应假设能直接 mount OverlayFS；QEMU 后端可在用户态实现虚拟块设备 CoW。

### 4.7 性能与设备约束

TCG 不使用宿主 KVM 时，Guest CPU 指令需要软件翻译/模拟。性能会显著低于硬件辅助虚拟化，尤其是启动阶段、JIT、图形和多核负载。不要在 README 中写固定“15%–35%”或“接近原生”等未经设备实测的数据。

必须测量：

- 冷启动/热启动耗时；
- Guest CPU 单核/多核吞吐；
- Guest 内存峰值、Host RSS 和 OOM 情况；
- 磁盘随机/顺序 I/O；
- 图形帧率、输入延迟和渲染 CPU 占用；
- 温度、功耗和持续运行降频；
- 不同 Host ABI、Android 版本和内存规格的兼容性。

### 4.8 路线 B 的安全与验收

QEMU/VMM 处理不可信 Guest 镜像，应限制可见目录、文件描述符、网络、设备访问、内存和 CPU；避免把 Host 文件系统根目录或宿主设备节点直接映射给 Guest。镜像解析器和虚拟设备模型需要边界测试、模糊测试和崩溃隔离。

验收至少包括：

- Guest Kernel 确实在 TCG 模拟 CPU 上启动；
- Guest Binder 使用 Guest Kernel 驱动，而非伪装成 Host socket；
- Guest system/vendor/userdata 分区按预期挂载；
- Guest 与 Host 文件、网络和设备边界可验证；
- 无 KVM 设备访问仍能启动最小 Guest；
- 对缺失驱动、内存不足和非法镜像有可诊断失败；
- 长时间运行不导致 Host UI 无响应或不可控 OOM。

## 5. Shizuku / ADB Shell 权限桥接（免 Root）

### 5.1 正确定位

Shizuku 通过 ADB 启动服务并让应用在用户授权范围内调用 Shell 身份的能力。通常是 UID 2000（Shell），不是 UID 0（Root）。它不是内核提权漏洞，也不等于应用可以绕过 Android 的 SELinux、DAC、AppOps 或系统服务权限检查。

因此，本项目把它设计为可选的 **Host Privilege Broker**：

- 不作为两条运行路线的必需依赖；
- 不负责虚拟 CPU 或 Guest Kernel；
- 只执行明确定义、用户授权且设备允许的宿主操作；
- 不假定 Shell 可以访问 /dev/kvm、修改内核、挂载任意文件系统或调用所有 AVF 私有接口；
- 无权限时返回真实错误并回退到普通 App 能力，不伪造成功。

### 5.2 建议的调用架构

```text
ZeroVMDroid UI
    |
Permission State / User Consent
    |
Shizuku Client API
    |
Shizuku Service (ADB-authorized shell context)
    |
Allowlisted Host Operations
    ├── read device/kernel capability metadata
    ├── inspect permitted system services
    ├── launch permitted helper commands
    ├── collect diagnostics
    └── check access to a requested interface
```

Root 环境可以另行接入 Root Controller，但必须与 Shizuku Shell 模式分开显示。不要把“Shell 可执行”误判为“Root 可执行”。

### 5.3 能力探测与策略

每项操作在执行前都应做 capability check，并保留结果：

| 操作 | Shell 授权后仍需验证 |
|---|---|
| 读取内核版本/CPU ABI | 命令与系统接口是否允许 |
| 检查 /dev/kvm | 节点存在、权限、SELinux 和 KVM ioctl 是否都满足 |
| 调用 AVF | 服务是否存在、API 是否公开、调用 UID 是否获准 |
| 启动自带 VMM | 可执行文件 ABI、动态库、SELinux 域、资源限制 |
| 文件访问 | 路径 DAC、SELinux 和存储策略 |
| mount / namespace | 内核配置、capability、SELinux 与系统策略 |
| 内核模块/EL2 控制 | 普通 Shell 不应假定具备此能力 |

### 5.4 关于“系统漏洞提权”与 Hook

不把利用系统漏洞从 Shell 提升到 Root、绕过 SELinux、隐藏提权痕迹或对其他应用/系统进程实施未授权注入作为产品方案。此类路径不可作为稳定、可维护的免 Root 功能：它依赖特定设备漏洞与补丁级别，会破坏安全边界，并可能导致设备损坏或数据泄露。

允许研究的 Hook 范围限定为：

- ZeroVMDroid 自己创建并控制的进程；
- 自己的 native loader 和 library shim；
- 自己定义的 RPC、虚拟设备和文件访问代理；
- 经用户明确授权的 Shizuku Shell 操作；
- 自建 Guest 内部的调试和兼容性 Hook。

禁止把伪造系统调用成功、修改其他应用安全逻辑、隐藏 Root/完整性状态或绕过第三方 RASP 作为验收目标。

## 6. 统一能力探测与后端选择

建议能力探测输出结构化结果，不以 Android 版本号做唯一决策：

```text
Host ABI / CPU features
  -> Android API / kernel release
  -> App sandbox and SELinux constraints
  -> Shizuku authorization (optional)
  -> /dev/kvm existence + open + KVM API probe (diagnostic only)
  -> AVF service / API availability (where supported)
  -> memory / storage / graphics capability
  -> Guest artifact compatibility
  -> select A, B, native VM, or unsupported
```

决策原则：

1. 有受支持且应用获准使用的原生 VM 接口时，可另行选择 Native VM；本文件两条免 Root 路线仍保持独立定义。
2. 目标是指定 Android 用户态程序，且 ABI/内核服务依赖可满足，选择路线 A。
3. 目标是独立 Guest Kernel、完整启动链或 Guest 驱动实验，选择路线 B。
4. 没有足够 Guest 工件或资源时，报告“可解析但不可运行”。
5. 不因为 Shizuku 授权成功就自动选择 KVM/AVF；必须实际探测。

## 7. 推荐工程目录

```text
app/
  feature-rom/
  feature-vm/
  feature-console/
  permission/
    shizuku/
    root/
core/
  model/
  orchestrator/
  capability/
  diagnostics/
image/
  probe/
  sparse/
  partitions/
  boot/
  filesystem/
runtime/
  api/
  container/
    supervisor/
    rootfs/
    elf-loader/
    bionic-compat/
    library-shim/
    syscall-compat/
    ipc-bridge/
    binder-compat/
    ashmem-compat/
  qemu-tcg/
    cpu/
    softmmu/
    machine/
    boot/
    virtio/
    display/
    network/
    snapshot/
  device-bridge/
  storage/
third_party/
  upstream/
tests/
  image-fuzz/
  container-compat/
  binder-compat/
  qemu-boot/
  security/
```

目录是职责建议，不代表所有组件都已实现。第三方源码应保留许可证、上游 commit 和本地补丁记录；不应复制不兼容许可证代码。

## 8. 分阶段实施计划

### Phase 0 — 能力与样本基线
- 收集不同 Android Host 版本、ABI、内核和设备能力报告；
- 建立 GSI/ROM 样本库及哈希；
- 建立“可解析/可准备/可启动”三档状态；
- 先验证 Shizuku 的真实权限边界，不尝试漏洞提权。

### Phase 1 — 镜像解析
- sparse、super、payload、boot、vendor_boot、init_boot、vbmeta；
- ext4/EROFS 只读解析；
- VINTF、ABI、Kernel release、模块和 AVF 工件扫描；
- 不执行 ROM 中的脚本。

### Phase 2A — 路线 A 最小容器
- 自有进程 supervisor；
- ELF/依赖分析；
- rootfs 私有视图与文件访问白名单；
- 自有 RPC 服务；
- 先运行小型用户态工具，再逐步增加 Android 用户空间服务；
- 建立共享 Host Kernel 的 UI 标识和安全测试。

### Phase 2B — 路线 B 最小 TCG Guest
- 选择固定 Guest ISA 与虚拟 machine profile；
- 构建 Android NDK 目标；
- 先启动测试 Linux Guest Kernel 和串口；
- 再增加 virtio-block 与最小 rootfs；
- 最后接入匹配的 Android Guest Kernel、ramdisk 和 GSI 分区。

### Phase 3 — Binder / 图形 / 网络扩展
- 对路线 A，优先做有限 Binder 客户端/服务代理，不先宣称完整 Binder 驱动仿真；
- 对路线 B，验证 Guest Kernel Binder 驱动；
- 分别实现基础显示、输入、网络和文件共享；
- 图形加速按协议与 Guest 驱动匹配情况逐步集成。

### Phase 4 — 稳定性与产品化
- 设备兼容矩阵；
- 长时间运行、OOM、温控和功耗测试；
- 镜像回滚、快照、数据清理；
- 安全审计、模糊测试和诊断导出；
- Compose + Material 3 管理 UI。

## 9. 关键技术风险与纠偏清单

| 常见误区 | 正确结论 |
|---|---|
| 用户态 socket FD 可以直接冒充 /dev/binder | 不可以；Binder ioctl、mmap、事务缓冲区和对象语义必须由兼容实现提供 |
| memfd 完全等价于 ashmem/GraphicBuffer | 不等价；共享内存、DMA-BUF、gralloc 和 fence 是不同接口 |
| PRoot 能让任意 Android init 在无 Root 下正常启动 | 不可以；它不能提供缺失的内核驱动、mount 能力、HAL 和 SELinux domain |
| seccomp 可以伪造所有特权系统调用成功 | 不可以；seccomp 是过滤机制，不能代替内核功能 |
| LD_PRELOAD 能拦截所有系统调用 | 不可以；静态链接、直接 syscall 和 linker namespace 等均可能绕过 |
| GSI system.img 包含完整可启动 VM | 不一定；通常还需匹配 Guest Kernel、ramdisk、vendor、DTB 和设备模型 |
| AVF APEX 就是 Hypervisor | 不对；AVF 是框架与用户空间组件，pKVM/EL2 依赖宿主内核和启动链 |
| Shizuku 就是 Root 或漏洞提权 | 不对；通常是用户授权的 ADB Shell 身份 |
| QEMU TCG 可以达到固定的原生性能比例 | 无法通用保证；必须对具体设备和负载实测 |
| ANGLE/gfxstream 自动提供完整 GPU 虚拟化 | 不对；Guest 驱动、传输协议和 Host renderer 必须兼容 |

## 10. 参考资料

- [Android Virtualization Framework](https://source.android.com/docs/core/virtualization)
- [AVF architecture](https://source.android.com/docs/core/virtualization/architecture)
- [pKVM modules](https://source.android.com/docs/core/virtualization/pkvm-modules)
- [Android GSI](https://source.android.com/docs/core/architecture/partitions/shared-system-image)
- [Android GKI](https://source.android.com/docs/core/architecture/kernel/generic-kernel-image)
- [Android Binder overview](https://source.android.com/docs/core/architecture/ipc/binder-overview)
- [AOSP Binder driver source](https://android.googlesource.com/kernel/common/+/refs/heads/android-mainline/drivers/android/)
- [QEMU TCG documentation](https://www.qemu.org/docs/master/devel/tcg.html)
- [QEMU system emulation](https://www.qemu.org/docs/master/system/introduction.html)
- [PRoot project](https://proot-me.github.io/)
- [Shizuku documentation](https://shizuku.rikka.app/)

---

## 最终架构原则

1. 路线 A 包含 A1 共享 Host Kernel 容器和 A2 内置独立 Guest Kernel Runtime 两种执行形态；A1 不是完整 Android VM，A2 必须有真实 VMM/CPU 执行与虚拟设备能力。
2. 路线 B 是 QEMU TCG 软件仿真 + 独立 Guest Kernel，是明确的纯用户态实现路径；A2 可采用非 QEMU 的自研/替代执行后端，也可在明确标注依赖时复用 TCG。
3. Binder 用户态代理必须实现真实协议语义；socket FD 本身不是 Binder 驱动。
4. Shizuku 是用户授权的 Shell 权限桥，不是漏洞提权或 Root 替代品。
5. Hook 只用于自有/授权进程的兼容层，不绕过宿主安全边界。
6. 所有能力按真实探测结果启用；不支持时明确报告，不伪造成功。
7. 用户态 Binder/容器方案必须同时规划共享内核 A1 与独立内核 A2；不得将 Binder 模拟本身描述为 Guest Kernel 执行引擎。
