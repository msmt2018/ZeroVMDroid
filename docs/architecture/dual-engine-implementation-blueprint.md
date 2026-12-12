# 双引擎落地实施蓝图

> 状态：架构与接口设计基线，不代表引擎已实现。本文将双引擎草案转化为可分阶段实现、可验证的工程边界。

## 1. 产品目标与执行模式

ZeroVMDroid 使用统一 Android/Kotlin 管理层、镜像处理层、Guest 配置模型和可插拔执行后端。必须区分：

| ID | 模式 | Guest Kernel | CPU 执行 | 目标 |
|---|---|---|---|---|
| A1 | 用户态 Binder/IPC 兼容容器 | 共享 Host Kernel | Host 原生执行 Guest 用户态进程 | 运行明确适配的用户态组件，不承诺原版完整 GSI 直接启动 |
| A2-HW | 内置 Guest Runtime + 授权硬件后端 | 独立 Guest Kernel | 受支持的 AVF/KVM 接口 | 平台能力和授权允许时运行独立 Guest |
| A2-SW | 内置 Guest Runtime + 非 QEMU 软件后端 | 独立 Guest Kernel | 自研/选定 CPU 模拟或 DBT + SoftMMU | 不依赖 Host KVM 的独立 Guest，是大型独立研发任务 |
| B | QEMU TCG Guest 后端 | 独立 Guest Kernel | QEMU TCG + SoftMMU | 纯软件模拟 Guest CPU 与虚拟设备 |

A2-HW、A2-SW 与 B 共享 Guest 生命周期、镜像、设备配置和 UI API，但底层执行实现不可混淆。A2-SW 必须有真实 CPU 执行引擎，不能只实现 Binder 代理。

## 2. 建议工程目录

    app/
      src/main/java/.../engine/
        EngineRouter.kt
        GuestProfile.kt
        GuestSession.kt
        ShizukuPermissionBridge.kt
        SurfaceOutputView.kt
    core/
      image/{sparse,payload,super,erofs,avb,partition,cow}/
      guest/{boot,config,lifecycle,devices,console,snapshot}/
      ipc/{binder-compat,fd-transfer,rpc}/
      security/{capability-probe,sandbox-policy}/
      backend-api/include/guest_backend.h
    native/
      CMakeLists.txt
      common/
      image-pipeline/
      backend-host-container/
      backend-avf/
      backend-softmmu/
      backend-qemu-tcg/
      display/
      audio/
      network/
    firmware-assets/
      profiles/
      kernels/
      dtb/
      ramdisks/
      virtual-device-manifests/
    third_party/
      upstream/
      patches/
      licenses/

third_party/upstream 只放实际导入并记录来源、版本和许可证的源码。ANGLE、gfxstream、Mesa、libavc/libhevc、zstd、xxHash、Mbed TLS 等不能因为出现在目录建议中就视为已下载或已集成。每个依赖都要记录上游版本、许可证、ABI/NDK 兼容性、构建目标和实际调用点。ANGLE/gfxstream 是图形栈组件，不是 Binder 或 Guest CPU 引擎。

## 3. 统一后端 ABI

Kotlin 层只依赖统一生命周期接口；C++ 后端通过稳定 C ABI 暴露能力，避免 JNI 直接泄漏 QEMU 内部结构。

    typedef enum {
        GUEST_BACKEND_HOST_CONTAINER = 1,
        GUEST_BACKEND_AVF = 2,
        GUEST_BACKEND_SOFTMMU = 3,
        GUEST_BACKEND_QEMU_TCG = 4
    } GuestBackendKind;

    typedef enum {
        GUEST_STATE_CREATED,
        GUEST_STATE_PREPARING,
        GUEST_STATE_BOOTING,
        GUEST_STATE_RUNNING,
        GUEST_STATE_STOPPING,
        GUEST_STATE_STOPPED,
        GUEST_STATE_FAILED
    } GuestState;

    typedef struct {
        uint32_t abi_version;
        GuestBackendKind kind;
        const char *backend_id;
    } GuestBackendDescriptor;

    typedef struct GuestBackend GuestBackend;

    int guest_backend_probe(GuestBackendKind kind, char *reason, size_t reason_cap);
    int guest_backend_create(const char *profile_json, GuestBackend **out);
    int guest_backend_prepare(GuestBackend *backend);
    int guest_backend_start(GuestBackend *backend);
    int guest_backend_pause(GuestBackend *backend);
    int guest_backend_resume(GuestBackend *backend);
    int guest_backend_stop(GuestBackend *backend);
    int guest_backend_get_state(GuestBackend *backend, GuestState *out);
    void guest_backend_destroy(GuestBackend *backend);

约束：
- 所有函数返回真实错误码；不得把权限拒绝、挂载失败、设备缺失伪造成成功。
- probe 只返回能力和原因，不执行未经授权的提权或安全策略绕过。
- 长操作必须可取消、可超时；状态变化通过事件队列通知 Kotlin。
- ABI 带版本号；Guest Profile 使用显式 schema 版本和校验。

## 4. A1：共享宿主内核容器

A1 只承诺运行经过验证的用户态程序或服务组合。Android 普通 App 通常不能任意创建 mount namespace、执行特权 mount、修改 cgroup 或注册内核字符设备。实现按应用沙箱能力选用：
- 私有目录 RootFS、路径解析与文件访问代理；
- ELF/Bionic 兼容性探测与依赖解析；
- 受控进程启动、环境变量、工作目录和信号管理；
- 可选的用户态 IPC/RPC 服务代理；
- 仅对经过适配的程序使用 LD_PRELOAD/PLT 包装。不能假设静态链接、直接 syscall、JNI/原生线程或所有 libc 变体都会经过同一 Hook 点。

### Binder 兼容层边界

Unix Domain Socket 可以承载自定义 RPC，但它本身不是 Binder 驱动。将 Socket FD 返回给 open(/dev/binder) 的调用者，并不能使 Android libbinder 的 ioctl/mmap 契约成立。可选方向：

1. 修改 Guest 用户态组件，使用项目定义的 RPC IPC；
2. 实现限定范围的 Binder wire/API 兼容层，并明确支持的 ioctl、对象类型、线程语义和库版本；
3. 需要完整 Android Framework 时，使用真正具有 Guest Binder 驱动的独立 Guest Kernel 后端。

FD 传递可使用 SCM_RIGHTS，但必须处理 FD 生命周期、权限、异常断连和资源上限；它不是零拷贝保证，也不自动兼容 Binder 对象、DMA-BUF、GraphicBuffer 或 sync fence。

A1 首个验收目标应是自有、可控的 Linux 用户态测试程序通过私有 RootFS 启动、读写文件、完成 RPC 往返与受控 FD 传递。不要以直接启动未经适配的 GSI init/zygote 作为 A1 MVP。

## 5. A2/B：独立 Guest Kernel 启动链

独立 Guest 至少需要：
- Guest CPU 执行后端（AVF/KVM、独立软件模拟器或 QEMU TCG）；
- Guest RAM、地址空间、异常/中断、定时器与 vCPU 生命周期；
- Kernel Image、DTB、bootconfig/cmdline、initramfs/vendor ramdisk；
- 虚拟块设备、串口/console、网络、输入设备；后续扩展 GPU、音频和 vsock；
- Guest Kernel 内的 Binder 驱动和正确设备节点；
- 匹配的 system/vendor/product/system_ext、动态分区元数据、fstab、AVB/vbmeta 策略；
- 独立 userdata 与 CoW overlay，原始镜像只读。

标准启动顺序：

    导入 ROM/GSI 与校验
      -> 解包 sparse/payload/super，识别分区与镜像格式
      -> 关联 boot/vendor_boot/init_boot、DTB、ramdisk、vendor、vbmeta
      -> 校验 Guest Kernel config 与设备模型兼容性
      -> 创建只读 backing image + 每实例 userdata/CoW
      -> 创建 Guest RAM、vCPU、interrupt controller、timer、virtio
      -> 装载 Kernel + DTB + ramdisk + bootconfig/cmdline
      -> Guest Kernel early boot
      -> first-stage init / fstab / logical partitions
      -> second-stage init / SELinux / property service
      -> servicemanager / hwservicemanager / vndservicemanager
      -> zygote / system_server / SurfaceFlinger / HAL
      -> Android Guest READY

system.img 单独不足以启动 Android。启动成功标准必须包括关键分区挂载、Guest Binder 驱动可用、init 阶段推进、核心服务状态和可重复的串口日志证据。

## 6. 镜像处理与 CoW

- Sparse 转 Raw、payload 解包、super/dynamic partition 解析、EROFS/ext4 检测分别实现并提供单元测试。
- EROFS 是只读文件系统；不要把提取 EROFS 与挂载 EROFS 混为一谈。
- A1 文件视图优先使用应用私有目录与显式映射；不能假设普通 App 可挂载 OverlayFS。
- A2/B 通过虚拟块设备暴露只读基础镜像和独立写层。QCOW2 只用于确实采用 QCOW2 的后端；也可选择项目定义的块级 CoW 格式。
- Hash 用于完整性/缓存索引，不是 AVB 签名验证替代品。AVB 策略必须按目标 Guest 启动配置显式处理，不默认伪造或移除校验状态。

## 7. Shizuku / ADB Shell 权限模型

Shizuku/无线调试可为用户明确授权的操作提供受限 Shell 身份。它不是 Root，也不保证访问 /dev/kvm、AVF 私有服务、任意 mount namespace、SELinux 策略或系统签名权限。实现必须：
- 运行前探测命令、UID、SELinux context、设备节点权限和平台 API；
- 只执行用户可见、明确授权且必要的操作；
- 把宿主权限代理与 Guest 内部权限分开；
- 权限不足时返回可诊断错误，不伪造 syscall 成功；
- 不通过系统漏洞提权或隐蔽 Hook 宿主系统进程扩大权限。

## 8. 图形输出边界

图形管线拆分为 Guest 虚拟 GPU/显示设备、命令传输协议、Host renderer、Android Surface 输出四层。ANGLE 可作为 Host GLES/Vulkan 转译层；gfxstream 是特定图形命令流/设备栈组件，必须按真实协议和配套 Guest/Host 实现集成。二者不能只通过一个 virtio_gpu_host.cpp 自动构成可用的 Android 虚拟 GPU。

MVP 先完成 Guest serial console 与无头启动；随后做简单 framebuffer/scanout 共享，再逐步接入 VirtIO-GPU、同步栅栏、buffer 生命周期与 Surface 生命周期。H.264/H.265 解码库不是启动 Android 图形桌面的必需依赖。

## 9. 阶段与验收门槛

### Phase 0 — 工程基线
- 建立 NDK/CMake 构建、ABI 版本、日志、错误码、测试框架。
- 审核 third_party 实际导入状态、许可证、构建方式和 ABI。
- 产物：可编译空后端插件和 capability report。

### Phase 1 — Image Pipeline
- 支持 sparse -> raw、payload/super 元数据读取、EROFS/ext4 识别、镜像校验。
- 产物：不启动 Guest 的镜像分析 CLI/Instrumentation 测试。

### Phase 2 — A1 可控用户态容器
- 启动自有 ARM64 测试 rootfs 程序；完成路径映射、信号、日志、RPC 与 FD 传递测试。
- 不以完整 GSI 已启动作为此阶段目标。

### Phase 3 — 独立 Guest 最小启动
- 先接入一个明确选定的执行后端；完成 vCPU、RAM、串口、定时器和最小 virtio-blk。
- 先启动测试 Linux Kernel，再验证 Android GKI/ramdisk 组合。
- QEMU TCG 与非 QEMU A2-SW 分别验收，不共享未经验证的内部实现。

### Phase 4 — Android Guest 启动
- 接入匹配的 Guest Kernel、DTB、ramdisk、vendor 和动态分区。
- 以 init 阶段、Binder、核心服务和日志作为逐级门槛。

### Phase 5 — Display / Input / Network
- framebuffer/scanout -> VirtIO-GPU -> 图形命令流；再接输入、网络、音频与 vsock。
- 每个设备模型必须有 Guest/Host 两侧协议测试。

### Phase 6 — 稳定性与性能
- 冷启动、热启动、崩溃恢复、CoW 多实例、内存压力、长时间运行、宿主兼容矩阵。
- 记录启动耗时、CPU、RSS、Guest RAM、I/O、帧率和错误率。

## 10. 对原始草案的具体修订

| 原草案表述 | 工程修订 |
|---|---|
| Socket FD 直接替代 /dev/binder | 只能作为自定义 RPC transport，不能直接满足 Binder ioctl/mmap ABI |
| SCM_RIGHTS 实现零拷贝 | 只传递 FD 引用；是否零拷贝取决于 buffer、驱动和同步机制 |
| fake_init 拉起 servicemanager/zygote 即可启动 GSI | 不成立；完整 Guest 需要独立内核、Binder 驱动、分区、SELinux、HAL 与完整启动链 |
| ptrace 伪造 mount/chroot 成功 | 不作为正常路径；必须返回真实能力/错误并避免状态欺骗 |
| 普通 App 可任意 OverlayFS | 不可假定；A1 使用受限私有文件视图，A2/B 使用 Guest 块设备 CoW |
| empty_vbmeta.img 默认禁用 AVB | 不应默认禁用；按目标 Guest 的签名/验证配置处理 |
| QEMU TCG + VirtIO + gfxstream 控制在 15 MB | 未经构建测量不可承诺；静态/动态依赖、架构和图形组件会显著影响体积 |

## 11. 当前实现状态声明

本蓝图只定义工程边界、接口和验收顺序。目录、ABI、Binder 兼容层、Guest CPU 模拟器、VirtIO 设备、GSI 启动链、图形转发均须以实际代码和测试结果为准。不得把设计文档、空壳类或编译通过的 JNI 包装描述为已实现完整虚拟机。
