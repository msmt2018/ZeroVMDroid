# Guest Display & Runtime Session Activity：Android Guest 启动、实时渲染与画面接管完整规划

> 文档类型：产品 Activity 设计 + Guest 图形架构 + Native/Android 接口规划 + 分阶段实施计划  
> 目标仓库：`msmt2018/ZeroVMDroid`  
> 状态：**规划基线（PLANNED）**。本文描述目标架构和验收标准，不代表对应模块或功能已经实现。  
> UI 技术：Jetpack Compose + Material 3；实时画面承载优先采用 Android `SurfaceView`；高性能图形处理放在独立 Native Renderer。  
> 核心原则：Guest 图像生成、Guest 图像传输、Host 图像呈现、截图/录像、VM 运行状态快照必须分层实现。

---

## 1. 目标、范围与术语

本功能定义为 **VM Runtime Display & Session Activity（虚拟机运行显示与会话 Activity）**，负责将 Guest Android 从启动到桌面运行的状态、实时图形输出、输入回传、画面捕获和运行控制统一呈现给用户。

目标能力：

1. 创建/绑定 VM Session，显示真实运行状态。
2. 展示从 Guest Kernel、init、Android Framework 到 Launcher 的启动过程。
3. 将 Guest Android 的真实图形输出实时呈现在 Host Activity。
4. 支持缩放、旋转、分辨率/DPI 配置和全屏显示。
5. 将 Host 触摸、键盘、鼠标输入映射到 Guest 虚拟输入设备。
6. 支持 Guest 原始画面截图、录制和可选网络转发。
7. 展示 FPS、帧延迟、丢帧、GPU/CPU 渲染耗时、内存等诊断指标。
8. 为后续 VM 运行时快照/恢复预留接口，但不能把图片快照误称为 VM 状态快照。

### 1.1 必须区分的五个责任域

| 责任域 | 内容 | 主要实现位置 |
|---|---|---|
| Guest 图像生成 | App、System UI、SurfaceFlinger、Composer/HWC、Gralloc | Guest Android |
| Guest 图像输出 | 虚拟显示设备、Guest Kernel 驱动、VirtIO-GPU/scanout | Guest Kernel + VMM |
| Host 图像呈现 | 帧队列、Fence、Native Renderer、SurfaceView | Native Display + Android |
| Display Capture | 截图、录像、实时画面流 | Capture/Stream |
| VM Runtime Snapshot | vCPU、RAM、设备、磁盘/COW 一致性状态 | VMM + Device State + Storage |

### 1.2 架构边界

- Guest Android 内部的 SurfaceFlinger 不会自动把画面显示到 Host Activity；必须存在虚拟显示设备和 Host-Guest 帧传输通道。
- Activity 不负责 VMM、Guest Kernel、GPU 驱动或虚拟显示设备实现。
- 普通 APK 不自动获得 Root、`/dev/kvm`、EL2、任意设备节点或 AVF 管理权限；后端必须由 capability probe 决定。
- AVF 是可选的受平台支持后端，不等于自研 VMM，也不保证 Guest 中可以嵌套创建 L2 VM。
- ZeroDroid 的生产核心执行引擎保持独立实现；QEMU/AEmulator 不作为生产核心依赖。Cuttlefish、Goldfish、QEMU、crosvm 等只在许可证和项目约束允许的范围内用于协议/接口研究、差分测试或可选平台后端，不复制 AEmulator 源码、二进制或生成产物。
- A1 共享 Host Kernel 的容器模式不是独立 Guest Kernel VM；A2 才是独立 Guest Kernel 执行路线。Activity 必须显示真实后端类型和隔离等级。

---

## 2. 总体架构

### 2.1 分层架构图

```mermaid
flowchart TB
    UI["VM Session Activity<br/>Compose Material 3 · 状态 · 控制 · 快照入口"]
    VM["Session / VM Orchestrator<br/>Lifecycle · State Machine · Runtime Events"]
    DISP["Guest Display Controller"]
    TRANS["Display Transport<br/>Frame Queue · Metadata · Fence · Buffer Ownership"]
    RENDER["Host Display Renderer<br/>SurfaceView · Native GLES/Vulkan · Viewport"]
    CAP["Capture Pipeline<br/>Snapshot · MediaCodec · Stream"]
    GUEST["Guest Android Graphics<br/>App → BufferQueue → SurfaceFlinger → Composer/HWC"]
    VDEV["Virtual Display Device<br/>VirtIO-GPU/2D Scanout · Framebuffer"]
    KERNEL["Guest Kernel + Native VMM<br/>vCPU · RAM · IRQ · Timer · VirtIO"]
    INPUT["Input Bridge<br/>Touch · Keyboard · Mouse → Guest Input Device"]

    UI <--> VM
    UI <--> DISP
    VM --> KERNEL
    GUEST --> VDEV
    VDEV --> KERNEL
    KERNEL --> TRANS
    TRANS --> RENDER
    TRANS --> CAP
    UI --> INPUT
    INPUT --> KERNEL
    DISP --> TRANS
```

### 2.2 分层职责

| 层 | 职责 | 禁止事项 |
|---|---|---|
| Compose UI | 页面、控制、状态、面板和导航 | 不逐帧创建 Bitmap；不直接操作 Native 指针 |
| View/Surface Host | Surface 生命周期、输入区域、窗口/Insets | 不承担 Guest Runtime 生命周期 |
| Kotlin Domain | Session 状态机、Use Case、Flow 事件、配置 | 不依赖具体 GLES/Vulkan 实现 |
| Display Controller | 后端选择、Surface attach/detach、截图协调 | 不绕过帧所有权和 Fence |
| Native Display | 帧队列、转换、渲染、同步、指标 | 不依赖 Activity 对象长期存活 |
| Guest Display Device | Guest scanout、显示模式、虚拟设备寄存器/队列 | 不伪造 Guest Android 图像输出 |
| Native VMM | Guest CPU、RAM、设备模型、IRQ、Timer、运行控制 | 不把 Binder/Hook 当成 VM 执行核心 |
| Capture/Stream | 独立截图、编码、转发队列 | 不阻塞实时显示队列 |

### 2.3 推荐图形后端分阶段实现

| 后端 | 用途 | 优先级 | 说明 |
|---|---|---:|---|
| Software Framebuffer | 先验证帧传输和 Activity 显示 | P0 | RGBA8888，测试帧与最小 Guest 输出 |
| VirtIO-GPU 2D / Scanout | Guest 2D 显示路径 | P1 | 定义资源、scanout、更新和同步协议 |
| Host Native Renderer | Host GLES/Vulkan 纹理渲染、缩放、旋转、色彩转换 | P1 | 与 UI 解耦 |
| Shared GPU Buffer | 减少 CPU readback/copy | P2 | 需要格式/modifier/fence/FD 生命周期兼容 |
| GPU 加速 Guest 图形 | Guest 图形命令经桥接执行 | P3 | 需独立协议适配和安全边界 |
| Multi-display | 多显示器/虚拟屏 | P4 | 在单显示稳定后实现 |

先实现 Software Framebuffer + SurfaceView，验证完整数据通路；再实现 VirtIO-GPU 2D；最后评估共享 GPU Buffer 和 GPU 加速。GPU 后端失败时必须可降级到可用的 2D 路径，不能导致整个 VM 无法启动。

---

## 3. Guest Android 启动状态机

### 3.1 状态定义

| 状态 | 含义 | 进入条件/证据 |
|---|---|---|
| PREPARING | 校验 ROM、Boot Bundle、权限、资源 | 工件清单和 capability probe |
| VM_INITIALIZING | 建立 VM、Guest RAM、vCPU、设备 | VMM 初始化事件 |
| KERNEL_BOOTING | Guest Kernel 执行 | vCPU 已运行、串口/内核日志 |
| INIT_STARTING | first-stage/second-stage init | Guest init 事件或可验证日志 |
| ANDROID_SERVICES_STARTING | servicemanager、HAL、System Server 等 | Guest 服务探测 |
| GRAPHICS_INITIALIZING | Gralloc、Composer、Display 初始化 | Guest Display Backend ready |
| BOOT_ANIMATION | Android 开机动画输出 | Guest 真实帧/bootanimation 阶段信号 |
| FRAMEWORK_READY | Framework 核心服务就绪 | System Server/Framework 探测 |
| HOME_READY | Launcher 首帧已显示 | Launcher/窗口/帧事件 |
| RUNNING | 正常交互 | Guest 输入和显示管线可用 |
| PAUSED / SUSPENDING / SUSPENDED / RESUMING | 暂停/挂起生命周期 | Runtime 控制结果 |
| STOPPING / STOPPED | 关闭过程 | Guest shutdown/VMM stop 完成 |
| BOOT_FAILED / KERNEL_PANIC | 启动失败或内核崩溃 | 结构化错误/Crash/Panic |
| DISPLAY_UNAVAILABLE | VM 运行但无可用画面 | Display Backend 错误/超时 |
| GPU_BACKEND_FAILED | GPU 路径失败 | Renderer/Device 错误 |
| GUEST_UNRESPONSIVE | Guest 心跳或调度超时 | Watchdog/heartbeat 判定 |

不能用 Activity 计时器或虚构百分比推断开机进度。无法准确量化的阶段显示阶段名称和 indeterminate 状态；只有 Guest 提供真实进度时才显示百分比。

### 3.2 启动状态流

```mermaid
stateDiagram-v2
    [*] --> PREPARING
    PREPARING --> VM_INITIALIZING: artifacts/capabilities valid
    PREPARING --> BOOT_FAILED: validation failed
    VM_INITIALIZING --> KERNEL_BOOTING: vCPU started
    VM_INITIALIZING --> BOOT_FAILED: VM create failed
    KERNEL_BOOTING --> INIT_STARTING: init evidence
    KERNEL_BOOTING --> KERNEL_PANIC: panic
    INIT_STARTING --> ANDROID_SERVICES_STARTING: init services
    ANDROID_SERVICES_STARTING --> GRAPHICS_INITIALIZING: graphics services
    GRAPHICS_INITIALIZING --> BOOT_ANIMATION: first guest frame/animation
    BOOT_ANIMATION --> FRAMEWORK_READY: framework ready
    FRAMEWORK_READY --> HOME_READY: launcher visible
    HOME_READY --> RUNNING
    RUNNING --> PAUSED: pause
    PAUSED --> RUNNING: resume
    RUNNING --> STOPPING: shutdown
    STOPPING --> STOPPED
    GRAPHICS_INITIALIZING --> DISPLAY_UNAVAILABLE: display timeout/error
    DISPLAY_UNAVAILABLE --> RUNNING: display recovered
    RUNNING --> GUEST_UNRESPONSIVE: watchdog
    GUEST_UNRESPONSIVE --> RUNNING: heartbeat restored
```

### 3.3 事件接口建议

```kotlin
sealed interface VmRuntimeEvent {
    data object Preparing : VmRuntimeEvent
    data object VmCreated : VmRuntimeEvent
    data object KernelStarted : VmRuntimeEvent
    data object InitStarted : VmRuntimeEvent
    data object AndroidServicesReady : VmRuntimeEvent
    data object DisplayReady : VmRuntimeEvent
    data object FirstFramePresented : VmRuntimeEvent
    data object BootAnimationStarted : VmRuntimeEvent
    data object FrameworkReady : VmRuntimeEvent
    data object HomeReady : VmRuntimeEvent

    data class BootProgress(
        val stage: String,
        val progress: Float? // null means indeterminate
    ) : VmRuntimeEvent

    data class BootFailed(
        val reason: String,
        val recoverable: Boolean
    ) : VmRuntimeEvent

    data class RuntimeError(
        val code: String,
        val message: String
    ) : VmRuntimeEvent
}
```

事件通过 Kotlin Flow/SharedFlow 进入 ViewModel。Native VMM 通过稳定 C ABI/JNI 回传事件，再映射为 Kotlin 领域事件。事件需带 sessionId、monotonic timestamp、sequence、source component 和 error context，避免多 VM/重连时事件串线。

### 3.4 启动时间指标

分别记录并展示：

- VM 创建开始/完成；
- Guest Kernel 首次运行；
- first-stage init；
- 分区挂载完成；
- servicemanager / System Server 就绪；
- SurfaceFlinger 就绪；
- Display Backend ready；
- 首帧生成、首帧接收、首帧呈现；
- Boot Animation 开始/结束；
- Framework Ready；
- Launcher Ready。

这些指标用于定位慢启动来自 Kernel、分区、HAL、Framework 还是图形管线。

---

## 4. 实时显示组件与帧数据管线

### 4.1 Host 组件选择

**主显示区域优先采用 SurfaceView**，并由独立 Native Renderer 或专用渲染线程向其 Surface 提交帧。Compose 只负责控制层、状态层和浮层。

- SurfaceView：默认主画布，适合独立 Surface 和高频帧提交。
- Compose Overlay：工具栏、启动阶段、鼠标光标、触控提示、诊断浮层。
- TextureView：作为需要参与 View 层级变换/裁切的可选方案；应实测合成和延迟开销。
- Native Renderer：负责纹理上传、格式转换、缩放、旋转、色彩空间处理和 GPU 同步。

禁止每帧把 Guest 数据转为 Compose Image/Bitmap 再重组 UI；这会增加内存复制、GC 和 UI Thread 压力。

### 4.2 完整帧数据链

```text
Guest Android App / System UI
  → Guest BufferQueue
  → Guest SurfaceFlinger
  → Guest Composer / Display HAL
  → Virtual Display Device / VirtIO-GPU Scanout
  → Guest Kernel Display Driver
  → Native VMM Display Backend
  → Display Transport
  → Host Frame Queue
  → Native Renderer
  → SurfaceView Surface
  → Host SurfaceFlinger
  → Physical Android Display
```

Guest 侧必须有与 VMM 设备模型匹配的虚拟显示设备、Guest Kernel 驱动和 Android 图形 HAL/Composer 适配。仅在 Host 端创建 RGBA 数组并显示测试图，不代表 Android Guest 图形栈已打通。

### 4.3 帧描述结构

```cpp
struct GuestFrameInfo {
    uint64_t sequence;
    uint64_t timestamp_ns;

    uint32_t width;
    uint32_t height;
    uint32_t stride;

    uint32_t pixel_format;
    uint32_t color_space;

    uint64_t buffer_id;
    int32_t acquire_fence_fd;
    uint32_t flags;
};
```

实际 ABI 必须进一步定义结构体版本、对齐、FD 所有权、句柄有效期、错误码、buffer generation 和跨进程传递规则。不要把裸指针或 Native 内部对象地址暴露给 Kotlin。

### 4.4 像素格式与缓冲区

首期：

- RGBA8888：软件帧输出和调试。
- BGRA8888：平台/后端兼容。
- RGB565：低内存可选模式。

后续：

- NV12/YUV420：编码和视频处理路径。
- GPU Native Buffer：共享图形资源。
- 其他格式按真实 Guest/Host renderer 能力协商。

每个 Buffer 元数据需包含 width、height、stride、format、usage、modifier（如适用）、plane layout、色彩空间、acquire/release fence 和 generation。FD 传递不等于零拷贝；DMA-BUF/Native Buffer 也必须处理跨设备兼容和同步。

### 4.5 Buffer 所有权与 Fence

标准生命周期：

1. Producer 获取空闲 buffer。
2. Producer 完成写入并提交 metadata/acquire fence。
3. Host Consumer 等待 acquire fence。
4. Renderer 提交显示。
5. Consumer 在 GPU/显示不再使用 buffer 后发出 release。
6. Producer 重新获得 buffer。

必须明确：
- 生产者不得在 Consumer 读取时覆写 buffer。
- buffer 不能被无限期持有。
- Fence wait 不得阻塞 UI Thread。
- Surface 销毁/重建时旧 buffer generation 必须失效或安全排空。
- Capture/Recording 不得长期占用 Live Queue 的全部 buffer。

### 4.6 队列策略

区分三种队列：

| 队列 | 目标 | 策略 |
|---|---|---|
| Live Queue | 最低延迟实时画面 | 有界；优先最新帧；过期帧可丢弃 |
| Capture Queue | 截图完整性 | 独立获取一帧；不阻塞实时呈现 |
| Recording Queue | 编码连续性 | 有界队列、背压、可配置丢帧/降帧策略 |

初期可评估三缓冲，但缓冲数必须由实测生产/消费节奏和 Fence 延迟决定，不能对所有设备固定。Host VSync、Guest 帧率和显示刷新率分开统计；Host 重复显示同一帧不能算作 Guest 新帧。

### 4.7 分辨率、缩放、旋转和 DPI

支持：

- 竖屏/横屏；
- Guest 自定义分辨率；
- Fit（等比完整显示）、Fill（裁切填充）、1:1；
- 双指缩放、拖动画布；
- 0/90/180/270 度旋转；
- Guest density/DPI；
- Host Insets、安全区域；
- 显示区域与输入区域一致的坐标变换。

Guest 分辨率与 Host 手机屏幕分辨率独立。切换分辨率必须由 Guest Display Backend 和 Guest Android 显示配置协同完成，不能只把 Host 图像拉伸。

---

## 5. 输入接管与坐标映射

### 5.1 输入路径

```text
Host Touch / Keyboard / Mouse
  → Activity Input Surface
  → Viewport Transform (scale/offset/rotation/crop)
  → Guest Input Controller
  → Native Input Device
  → Guest Kernel virtual input device
  → Guest Android InputReader
  → InputDispatcher
  → Guest App / System UI
```

不能把触摸事件直接注入 Host Android 系统输入队列。输入必须通过 ZeroDroid 虚拟输入设备进入 Guest。

### 5.2 输入类型

| 输入 | Guest 侧目标 |
|---|---|
| 单指/多指触摸 | Virtual Touchscreen，支持 pointer ID、pressure、tool type |
| 鼠标移动/按键/滚轮 | Virtual Mouse |
| 键盘 | Virtual Keyboard / KeyEvent |
| 返回/音量/方向键 | Guest Key Input |
| 剪贴板 | 明确授权的 Host-Guest Clipboard Bridge |
| 显示旋转 | Guest Display Configuration |

### 5.3 坐标变换

必须实现可逆变换，涵盖：
- Host View 坐标；
- 内容区域 Insets；
- Fit/Fill/1:1 的缩放；
- 居中偏移和裁切；
- 旋转；
- Guest 实际像素尺寸；
- 多点触控 pointer 轨迹连续性。

测试必须覆盖边缘、刘海屏、横竖屏切换、画面缩放中触摸、Surface 重建以及多点手势。

---

## 6. 截图、录像、画面转发与快照

### 6.1 Guest Display Snapshot（图像快照）

从 Guest Display Pipeline 获取帧，不默认使用宿主屏幕截图接口。

功能：
- 当前帧截图；
- 指定时间点截图；
- 启动阶段自动截图；
- Boot Failure / Kernel Panic 最后帧；
- 连续截图；
- PNG/JPEG/WebP；
- 原始分辨率或指定尺寸；
- 关联日志和启动阶段。

流程：

```mermaid
flowchart TD
    A["Capture Request"] --> B["Capture Scheduler"]
    B --> C["Acquire completed Guest frame"]
    C --> D["Wait acquire fence"]
    D --> E["GPU/CPU readback or buffer export"]
    E --> F["Color conversion / resize"]
    F --> G["PNG / JPEG / WebP encoder"]
    G --> H["Snapshot Storage"]
    H --> I["Metadata + hash + VM/session linkage"]
```

元数据至少包括：VM ID、Session ID、Guest timestamp、Host timestamp、frame sequence、resolution、pixel format、backend、boot stage、文件 hash 和创建来源。

### 6.2 Guest Display Stream（Guest 画面转发）

将 Guest 原始画面经编码和网络传输给外部客户端。建议从 Display Pipeline 获取帧，不捕获整个 Host Activity。

组成：
- Frame Source；
- Encoder；
- Stream Session；
- Transport（局域网/安全认证通道）；
- Remote Decoder/Viewer；
- 输入回传（单独授权和安全控制）。

远程画面传输必须有配对/认证、会话密钥、访问控制、带宽限制和明确的停止机制；不能默认开放公网监听。

### 6.3 Host Screen Capture（宿主屏幕投射）

如果需要分享整个 ZeroDroid Activity（包含工具栏、状态面板和 Guest 画面），可选用 Android MediaProjection。它捕获的是 Host 屏幕/应用显示内容，不是 Guest 原始帧接口；需要用户授权，并遵循相应 Android 版本的前台服务、权限和生命周期要求。

| 能力 | Guest Display Stream | Host MediaProjection |
|---|---|---|
| 捕获对象 | Guest 输出 | Host 屏幕/应用显示 |
| 包含 ZeroDroid 工具栏 | 默认否 | 可包含 |
| Guest 原始分辨率 | 可保留 | 取决于 Host 捕获尺寸 |
| Guest 截图首选 | 是 | 否 |
| 分享完整 Activity | 否 | 是 |

### 6.4 录像

录像使用独立编码队列，建议：
- MediaCodec 硬件编码优先；
- MediaMuxer 封装 MP4；
- EGL/纹理路径连接编码器输入 Surface（视后端实现）；
- H.264 优先，H.265 可选；
- 720p/1080p、30/60 FPS；
- 暂停/继续、分段、录制状态和空间配额；
- Guest Audio Backend 完成后再增加音轨与时间戳同步。

录制不能阻塞 Live Queue；编码器过载时执行明确策略（丢弃录制帧、降帧或停止录制并提示），不能拖慢 Guest VM。

### 6.5 VM Runtime Snapshot（运行时状态快照）

这不是图片。完整快照至少涉及：

- Guest RAM；
- vCPU 寄存器和执行状态；
- IRQ Controller、虚拟 Timer；
- VirtIO 队列与设备状态；
- 块设备/COW generation；
- Guest 图形设备状态；
- 时钟、RTC、随机数/熵设备状态；
- VM 配置、设备模型版本和快照 schema。

一致性流程：

```text
Snapshot Request
 → Freeze Guest scheduling / coordinated pause
 → Quiesce all virtual devices
 → Flush or record device queues/state
 → Capture vCPU + RAM
 → Capture COW disk generation and metadata
 → Capture display/device state
 → Write versioned manifest
 → Verify hashes and consistency
 → Resume Guest (when requested)
```

如果某设备无法冻结/导出一致状态，必须标记快照不完整/不可恢复。第一阶段只实现 Display Snapshot；后续再实现 VM Runtime Snapshot/Restore。

---

## 7. Activity 与 UI/UX 页面规划

### 7.1 页面信息架构

```mermaid
flowchart TD
    VM["VM List / VM Detail"] --> SESSION["VM Session Activity"]
    SESSION --> BOOT["Boot Progress"]
    SESSION --> DISPLAY["Live Guest Display"]
    SESSION --> LOGS["Console / Logs"]
    SESSION --> METRICS["Runtime Metrics"]
    SESSION --> DISPLAY_SETTINGS["Display Settings"]
    SESSION --> CAPTURE["Snapshots / Recording"]
    SESSION --> INPUT["Input Controls"]
    SESSION --> DIAG["Diagnostics"]
    CAPTURE --> SNAP_DETAIL["Snapshot Detail"]
    LOGS --> LOG_DETAIL["Log Detail / Export"]
```

### 7.2 主运行页面布局（Portrait）

以下是线框示例，不是最终视觉稿。实际内容使用 Material 3 colorScheme、typography、shape 和 dynamic color（适用时）。

```text
┌──────────────────────────────────────┐
│ ‹  VM Session             ⋮          │  TopAppBar
│    Android Guest · arm64             │
├──────────────────────────────────────┤
│ ● RUNNING      Guest Display 0       │  状态栏
│                                      │
│       ┌──────────────────────┐       │
│       │                      │       │
│       │   Guest Android      │       │
│       │                      │       │
│       │  SurfaceView Canvas  │       │  实时画面
│       │                      │       │
│       │                      │       │
│       └──────────────────────┘       │
│                                      │
│  60 FPS   1920×1080   16.7 ms        │  帧统计
├──────────────────────────────────────┤
│ [暂停] [截图] [录像] [全屏] [更多]   │  主操作
├──────────────────────────────────────┤
│ Runtime Metrics                      │
│ CPU       RAM       Render   Dropped │
│  --       --        -- ms     -- %   │
│                                      │
│ Display backend       Software / GPU │
│ Guest state           RUNNING        │
└──────────────────────────────────────┘
```

### 7.3 主运行页面布局（Landscape）

```text
┌────────────────────────────────────────────────────────────────────┐
│ ‹ VM Session   ● RUNNING     Android Guest                ⋮         │
├───────────────────────────────────────────────┬────────────────────┤
│                                               │ Session Controls   │
│                                               │ [Pause] [Resume]   │
│                                               │ [Snapshot] [Rec]   │
│             Guest SurfaceView                 │ [Fullscreen]       │
│                                               ├────────────────────┤
│                                               │ Runtime Metrics    │
│                                               │ FPS / Latency      │
│                                               │ CPU / RAM          │
│                                               │ Dropped Frames     │
│                                               ├────────────────────┤
│                                               │ Boot / Display     │
│                                               │ Backend / State    │
├───────────────────────────────────────────────┴────────────────────┤
│ Console / Logs / Input toolbar                                      │
└────────────────────────────────────────────────────────────────────┘
```

### 7.4 启动页面布局

```text
┌──────────────────────────────────────┐
│ ‹ VM Boot                 Android 14 │
├──────────────────────────────────────┤
│                                      │
│          ZeroDroid Guest             │
│          Starting Android            │
│                                      │
│  ✓ ROM / Boot Bundle validation      │
│  ✓ VM initialization                │
│  ✓ Guest Kernel                     │
│  ● Android init                     │
│  ○ System Services                  │
│  ○ Graphics initialization          │
│  ○ Boot Animation / First Frame     │
│  ○ Framework / Launcher             │
│                                      │
│  Elapsed  --:--     Stage: init      │
│                                      │
│  [Show serial console]               │
│  ┌────────────────────────────────┐  │
│  │ kernel/init diagnostic output  │  │
│  └────────────────────────────────┘  │
│                                      │
│  [Background]             [Stop VM]  │
└──────────────────────────────────────┘
```

黑屏期间必须区分：
- Guest Kernel 尚未启动；
- Kernel 已运行但 init 未完成；
- Android Framework 未完成；
- Display Device 未初始化；
- Display 已 ready 但没有有效帧；
- Host Surface 暂时不可用。

不能把以上情况统一显示成“黑屏/启动失败”。

### 7.5 Display Settings 页面

| 设置 | 选项/说明 |
|---|---|
| Resolution | Guest 原生模式、预设、自定义宽高 |
| Refresh Rate | Guest 输出目标刷新率 |
| Density/DPI | Guest density |
| Orientation | 自动、竖屏、横屏 |
| Scaling | Fit、Fill、1:1 |
| Renderer | Software、Native GPU（按能力） |
| Pixel Format | RGBA8888、BGRA8888 等协商结果 |
| Frame Rate Limit | 30/60 等 |
| VSync | 与 Host 显示节奏同步策略 |
| Frame Queue | 缓冲策略/延迟优先模式 |
| Cursor | 鼠标指针显示 |
| Touch Mapping | 坐标映射和输入模式 |

### 7.6 Capture / Snapshot 管理页面

- 最近截图、启动截图、异常截图；
- 录像列表、录制时长、文件大小；
- 图片/视频预览和导出；
- 快照元数据、Session 关联；
- 按 VM/时间/启动阶段筛选；
- 文件配额、清理和保留策略；
- Runtime Snapshot 单独分类，明确是否可恢复。

### 7.7 交互状态与错误反馈

每个操作必须有状态：
- Pause：请求中 → 已暂停 / 失败；
- Resume：请求中 → 已恢复 / 失败；
- Snapshot：采集帧 → 编码 → 保存 → 成功/失败；
- Recording：准备 → 录制 → 停止/编码完成；
- Display reconnect：Surface attach → backend rebind → first frame；
- Shutdown：Guest shutdown 请求 → 超时处理 → VMM stop。

不能在 Host action 返回前先展示成功。长操作使用可取消任务和结构化错误码。

---

## 8. Kotlin、Native 与 Service 模块规划

### 8.1 目标目录

以下为计划路径，不代表当前仓库已存在：

```text
app/src/main/java/com/zerovmdroid/ui/session/
  VmSessionActivity.kt
  VmSessionScreen.kt
  VmBootScreen.kt
  VmDisplayScreen.kt
  VmDisplayControls.kt
  VmSessionToolbar.kt
  VmRuntimePanel.kt
  VmLogPanel.kt
  VmSnapshotPanel.kt
  VmSessionViewModel.kt

core/runtime/
  VmRuntimeController.kt
  VmRuntimeState.kt
  VmRuntimeEvent.kt
  VmSessionRepository.kt

core/graphics/
  GuestDisplayController.kt
  GuestDisplayConfig.kt
  GuestFrame.kt
  GuestFrameInfo.kt
  FrameTransport.kt
  FrameScheduler.kt
  DisplayRenderer.kt
  DisplayViewport.kt
  DisplayTransform.kt
  DisplayMetrics.kt
  backend/DisplayBackend.kt
  backend/SoftwareDisplayBackend.kt
  backend/VirtioGpuDisplayBackend.kt
  backend/NativeGpuDisplayBackend.kt

core/input/
  GuestInputController.kt
  TouchMapper.kt
  MouseMapper.kt
  KeyboardMapper.kt

core/capture/
  SnapshotController.kt
  SnapshotMetadata.kt
  SnapshotEncoder.kt
  RecordingController.kt
  StreamController.kt

core/diagnostics/
  BootDiagnostics.kt
  FrameDiagnostics.kt
  RuntimeDiagnostics.kt

services/vm/
  VmSessionService.kt
  VmNotificationController.kt
  VmSessionBinder.kt

native/display/include/
  guest_display.h
  guest_frame.h
  frame_transport.h
  display_backend.h
native/display/src/
  software_renderer.cpp
  frame_queue.cpp
  display_scheduler.cpp
  gpu_renderer.cpp
  fence_manager.cpp
native/jni/
  vm_runtime_jni.cpp
  display_jni.cpp
  input_jni.cpp

test/graphics/
test/display/
test/capture/
test/input/
test/runtime/
```

### 8.2 Kotlin DisplayBackend 接口草案

```kotlin
interface DisplayBackend {
    suspend fun initialize(config: GuestDisplayConfig)

    fun attachSurface(surface: Surface)
    fun detachSurface()

    fun observeFrames(): Flow<GuestFrameInfo>

    suspend fun captureFrame(): GuestFrame

    suspend fun setDisplayConfig(config: GuestDisplayConfig)

    suspend fun release()
}
```

实现时必须补充：
- Surface attach/detach 的线程约束；
- buffer/FD/fence 所有权；
- captureFrame 的快照一致性；
- cancellation 与 timeout；
- backend generation；
- renderer capability；
- 错误码和恢复策略。

### 8.3 Activity 生命周期

- VM Session 生命周期由 Service/Runtime Session 管理器持有，不由 Activity 持有。
- Activity 只绑定 Session 并订阅 StateFlow/Flow。
- SurfaceHolder.Callback 负责 Surface 创建、销毁和重建绑定。
- Activity 重建、屏幕旋转、窗口模式切换不能重新启动 Guest。
- Activity 后台时可以降低 Host 渲染频率，但不能未经用户策略停止 Guest。
- Surface 丢失时暂停显示消费或释放显示资源，不应默认停止 VM。
- Pause、Suspend、Save Snapshot、Shutdown、Destroy 是不同命令。
- Service 是否需要前台运行及其权限/通知类型，按实际 VM 长任务和 Android 版本策略确定，不把 UI 前台状态当成 VM 存活条件。

---

## 9. 性能、资源和稳定性目标

以下是工程验收目标，不是当前实测成绩：

| 指标 | D1 基础目标 | 后续目标 |
|---|---:|---:|
| 软件帧输出 | 30 FPS | 60 FPS |
| 目标显示端到端延迟 | ≤50 ms | ≤25 ms |
| 连续显示稳定性 | 30 分钟 | 2 小时以上 |
| Buffer 泄漏 | 0 | 0 |
| Surface 重建 | 可恢复 | 不重启 Guest |
| 截图完整性 | 完整帧 + 元数据 | 原始帧与编码图一致 |
| 分辨率切换 | 单次正确 | 多模式往返稳定 |
| 前后台切换 | Session 保持 | Session/Renderer 独立恢复 |

采集指标：
- Guest produced FPS；
- Host presented FPS；
- frame sequence gap / dropped frame；
- queue depth；
- acquire/release Fence wait；
- CPU copy/readback 时间；
- GPU render 时间；
- frame submit/present latency；
- buffer allocate/reuse 数；
- Native/Java 内存；
- capture encode latency；
- encoder throughput；
- Surface reconnect time；
- Guest CPU/RAM 和温度/降频信息（可获取时）。

必须区分 Guest FPS 和 Host FPS。Host 重复显示旧帧不能计为 Guest 新帧；帧生成、帧接收、帧提交、物理呈现的时间戳需要分开记录。

---

## 10. 测试计划与验收

### D0：接口和数据契约
- 定义 Frame ABI、metadata、Fence、FD 所有权、错误码；
- 定义 DisplayBackend、Runtime Event、Session 生命周期；
- Kotlin/Native ABI 版本检查。
- 验收：测试帧可以通过接口进入 Host 显示层；无未定义资源所有权。

### D1：Software Framebuffer + SurfaceView
- 生成色条、棋盘格、移动图形、随机帧；
- 30 FPS 起步；
- 验证旋转、缩放、Insets、Surface 重建；
- 验收：持续 30 分钟无 buffer 泄漏、无 UI Thread 阻塞。

### D2：Guest Kernel Display Device
- 实现虚拟显示设备和 Guest Kernel 驱动；
- Guest Framebuffer/scanout；
- VirtIO transport/queue；
- Host Native Frame Transport。
- 验收：由真实 Guest Kernel 产生的帧到达 SurfaceView。

### D3：Android Guest Graphics
- Guest Gralloc/Composer/HWC 适配；
- SurfaceFlinger 输出；
- Boot Animation；
- Framework/Launcher。
- 验收：真实 Guest 开机动画和 Launcher 显示，不得使用预制截图伪装。

### D4：输入接管
- Touch/Multitouch/Mouse/Keyboard；
- 坐标变换；
- 旋转/缩放时连续触摸；
- 验收：Host 操作进入 Guest InputReader/InputDispatcher，且不注入 Host 系统输入队列。

### D5：截图、录像、转发
- PNG/JPEG/WebP；
- MediaCodec/MediaMuxer；
- Guest Display Stream；
- 编码器过载、网络断开、权限撤销。
- 验收：截图/录像/转发不会阻塞 Guest 实时显示。

### D6：GPU 优化
- Native GLES/Vulkan；
- GPU Buffer Sharing；
- Fence；
- format/modifier；
- fallback。
- 验收：支持设备 GPU 路径稳定；不支持设备退回 Software/2D 后端。

### D7：VM Runtime Snapshot/Restore
- RAM/vCPU/device/COW snapshot；
- freeze/quiesce；
- schema/version；
- crash consistency；
- restore compatibility。
- 验收：恢复后 Guest 能继续运行并通过文件系统和设备状态一致性测试。

### 必测场景

1. Activity 创建/销毁/旋转/多窗口；
2. Surface 快速销毁和重建；
3. Guest 启动时 Host 切后台；
4. Guest 正在输出帧时暂停/恢复/关机；
5. Guest 输出分辨率变化；
6. Host 显示刷新率变化；
7. Fence 超时、buffer 丢失、Native Renderer 崩溃；
8. GPU 后端不可用/运行中失效；
9. Capture 与 Recording 同时工作；
10. 编码器过载、磁盘空间不足；
11. Guest Kernel Panic、Android Framework 卡死；
12. 多 VM Session 事件隔离；
13. 长时间运行、内存压力、低电量/热降频。

---

## 11. 开发阶段与依赖顺序

```mermaid
flowchart TD
    D0["D0 Contracts / State Machine / ABI"] --> D1["D1 Software Framebuffer + SurfaceView"]
    D1 --> D2["D2 Guest Kernel Display Device + Transport"]
    D2 --> D3["D3 Android Guest SurfaceFlinger / Boot Animation"]
    D3 --> D4["D4 Input Mapping / Guest Input"]
    D4 --> D5["D5 Snapshot / Recording / Stream"]
    D5 --> D6["D6 GPU Sharing / GLES / Vulkan"]
    D6 --> D7["D7 Runtime Snapshot / Restore"]
```

| 阶段 | 主要交付 | 依赖 | 状态 |
|---|---|---|---|
| D0 | ABI、事件、状态机、模块边界 | 工程基线 | PLANNED |
| D1 | 测试帧、SurfaceView、基础指标 | D0 | PLANNED |
| D2 | Guest Kernel 虚拟显示设备、Native 帧通道 | D1 + Guest Kernel/VMM | PLANNED |
| D3 | Android 图形栈和真实开机画面 | D2 + Guest HAL | PLANNED |
| D4 | 输入接管 | D3 + 虚拟输入设备 | PLANNED |
| D5 | 截图、录像、画面转发 | D1/D3 | PLANNED |
| D6 | GPU 共享和加速 | D2/D3 | PLANNED |
| D7 | VM 运行时快照与恢复 | VMM/所有设备状态导出 | PLANNED |

优先级必须遵循：先证明帧管线，再证明 Guest Kernel 输出，再证明 Android 图形栈，最后做 GPU 加速和复杂快照。不能先做一套精美 Activity 就宣称完整 Android Guest 已经可运行。

---

## 12. 源码职责与现有仓库关系

当前 `main` 的源码地图记录 App 可见入口很少，Native Display、完整 Runtime 和 Session Activity 仍属于规划。建议把本功能纳入现有目标模块：

| 现有规划模块 | 本功能对应职责 |
|---|---|
| app / UI session | VmSessionActivity、Boot/Display/Runtime 页面 |
| core:backend-api | GuestBackend、Runtime Event、Display capability |
| core:vm-orchestrator | VM Session 生命周期和状态机 |
| core:diagnostics | BootTrace、FrameDiagnostics、RuntimeMetrics |
| native:display | Framebuffer、scanout、Frame Queue、Renderer |
| native:virtio | virtio-gpu/2D transport 和队列 |
| native:input | Guest 虚拟输入设备 |
| native:runtime | vCPU/设备运行、事件和生命周期 |
| core:capture（新增建议） | Display Snapshot、Recording、Stream |
| services/vm（新增建议） | VM Session 后台生命周期和通知 |

建议新增/明确模块：
- `core:graphics`：Kotlin Display API、Surface binding、viewport、metrics；
- `core:capture`：截图/录像/转发任务；
- `native:display`：C/C++ Display pipeline；
- `test:graphics`、`test:display`、`test:capture`：测试。

新增模块前先核查当前 Gradle settings 和已有模块，不要重复创建职责相同的模块。

---

## 13. 风险与技术决策

| 风险 | 影响 | 缓解 |
|---|---|---|
| Guest 无真实 Display Device | 永远无法显示真实 Android 桌面 | 先实现 Guest Kernel 设备和驱动 |
| Guest/Host Gralloc ABI 不一致 | 黑屏、崩溃、花屏 | 自定义稳定传输 ABI，明确格式协商 |
| Fence/FD 生命周期错误 | 卡死、buffer corruption、泄漏 | RAII、generation、超时和压力测试 |
| Compose 逐帧 Bitmap | GC、卡顿、CPU/内存复制 | SurfaceView + Native Renderer |
| Activity 与 VM 生命周期耦合 | 旋转/返回导致 Guest 意外停止 | Service/Session 管理 |
| Capture 阻塞 Live Queue | 交互延迟和丢帧 | 分离队列与独立线程 |
| 误判开机进度 | 诊断失真 | 只消费 Guest 真实事件 |
| GPU 不可用 | VM 无画面或无法启动 | Software/2D fallback |
| 快照仅保存 RAM | 恢复后设备状态不一致 | 设备状态与 COW 一致性协议 |

### 13.1 关键决策记录

1. 主显示区域采用 SurfaceView；TextureView 作为可测量的备选。
2. Compose 不参与逐帧像素绘制。
3. 首个可运行目标为 Software Framebuffer + SurfaceView。
4. Guest 真正显示 Android UI 需要 Guest Kernel 显示设备、Guest HAL/Composer 和 SurfaceFlinger 适配。
5. 实时画面、截图、录像和 VM 状态快照使用不同队列/接口。
6. VM 生命周期与 Activity 生命周期解耦。
7. GPU 加速是后续优化，不作为第一阶段启动前置条件。
8. 生产核心执行引擎不依赖 QEMU/AEmulator。

---

## 14. 官方资料与协议参考

以下资料用于接口研究和实现校验；最终实现还应固定对应 AOSP/API/Kernel 版本：

- Android Graphics Architecture：<https://source.android.com/docs/core/graphics/architecture>
- SurfaceFlinger / WindowManager：<https://source.android.com/docs/core/graphics/surfaceflinger-windowmanager>
- Hardware Composer HAL：<https://source.android.com/docs/core/graphics/implement-hwc>
- SurfaceView API：<https://developer.android.com/reference/android/view/SurfaceView>
- TextureView API：<https://developer.android.com/reference/android/view/TextureView>
- MediaProjection：<https://developer.android.com/media/grow/media-projection>
- MediaCodec：<https://developer.android.com/reference/android/media/MediaCodec>
- MediaMuxer：<https://developer.android.com/reference/android/media/MediaMuxer>
- Android Virtualization Framework：<https://source.android.com/docs/core/virtualization>
- VirtIO Specification：<https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html>
- Android Kernel/VirtIO：<https://source.android.com/docs/core/architecture/kernel>

实现时必须记录实际使用的 API level、AOSP tag/commit、Kernel branch、VirtIO spec revision 和 Host GPU capability，避免将不同版本接口混用。

---

## 15. Definition of Done（完成定义）

只有满足以下条件才可将对应阶段标记为完成：

- [ ] 文档中的规划模块已映射到实际 Gradle/CMake/Rust target；
- [ ] Kotlin/Native ABI 有版本、所有权和错误契约；
- [ ] Guest 帧来源可追溯，能证明不是 Host 伪造画面；
- [ ] SurfaceView 生命周期重建不导致 Guest 重启；
- [ ] Guest/Host FPS、延迟、丢帧指标来自真实帧事件；
- [ ] 触摸输入经过虚拟输入设备进入 Guest；
- [ ] 截图保留原始元数据和 hash；
- [ ] 录像/转发与实时显示队列隔离；
- [ ] GPU 路径有可验证 fallback；
- [ ] VM 快照与图片快照在 UI 和数据模型上严格区分；
- [ ] 单元、集成、设备和长稳测试有真实日志；
- [ ] 文档状态、源码地图和 CI 状态同步更新。

**最终验收标准：** 在支持的目标设备和明确的 Guest Profile 上，ZeroDroid 能够启动独立 Guest Kernel 与 Android Guest，接收 Guest 图形栈产生的真实帧，在 Host Activity 中持续显示 Android 开机动画和 Launcher，正确回传输入，并在 Activity 重建、截图、录制和后台切换时维持定义好的 VM Session 生命周期。



## ANGLE 图形后端扩展

ANGLE 集成的独立详细规格见 [`angle-graphics-backend-integration-plan.md`](angle-graphics-backend-integration-plan.md)。该扩展明确 Host ANGLE、Guest ANGLE 和 Remote GLES 的区别，并定义 ANGLE 与 VMM、Guest Virtual Display、Frame Transport、Capture 的接口边界。ANGLE 不替代原文档定义的 Software Framebuffer、Guest Display Device、SurfaceView 或 Snapshot/Recording 管线。
