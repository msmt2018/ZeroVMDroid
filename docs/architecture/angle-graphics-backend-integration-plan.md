# ZeroDroid ANGLE 图形引擎集成与 Guest Display 加速架构规划

> 状态：**PLANNED / Architecture Decision Draft**。本文是 ANGLE 集成设计，不代表 ANGLE 已经编译、链接或接入运行时。
> 上游：`https://chromium.googlesource.com/angle/angle`
> 仓库清单：`sources/upstream-repositories.tsv` 已包含 `angle` 项；不要重复添加第二条。
> 适用范围：VM Session Activity、Guest Android 图形输出、实时画面呈现、截图/录像/转发和图形诊断。
> 核心约束：ANGLE 是 GLES/EGL 图形 API 实现/转换层，不是 VMM、虚拟 GPU 设备、Guest 帧传输协议、截图系统或 VM 快照系统。

---

## 1. 目标与核心结论

将 ANGLE 纳入 ZeroDroid 图形体系，目标是：

1. 在 Android Host 上提供稳定、可选的 GLES/EGL 渲染执行后端。
2. 将 Guest 图形资源经过明确的虚拟 GPU/显示协议送入 Host。
3. 在 Host Renderer 中完成纹理合成、色彩转换、缩放、旋转和 Surface 呈现。
4. 在显示帧的正确生命周期中进行截图、录制和远程转发。
5. 根据设备 Vulkan/GLES 能力选择 ANGLE Vulkan、ANGLE GLES 或 Software fallback。
6. 将图形 API 转换、Guest GPU 虚拟化、帧传输、Host 显示、Capture 分离成独立模块，允许逐步替换后端。

### 1.1 关键事实

ANGLE 的主要职责是实现 OpenGL ES/EGL，并将 GLES API 调用转换到目标平台可用的图形 API/驱动后端。官方 README 列出的后端包括 Vulkan、OpenGL、OpenGL ES、Direct3D 等；Android 平台列有 GLES 和 Vulkan 后端。ANGLE 也包含 Shader Translator/Compiler。具体 API 版本和后端支持情况必须以所固定的上游 revision、平台构建配置和 conformance tests 为准。

ANGLE 不直接提供：
- Guest vCPU / Guest RAM / MMU / IRQ / Timer；
- VirtIO-GPU PCI/MMIO 设备模型；
- Guest Kernel DRM/virtio 驱动；
- Guest Gralloc/Composer/HWC 的完整虚拟化适配；
- Guest 到 Host 的远程 GL 命令传输协议；
- DMA-BUF/NativeBuffer 跨 VM 安全共享；
- Host Activity 的 Session 生命周期；
- 截图/录像/网络转发服务；
- vCPU/RAM/设备/COW 的 VM 运行时快照。

### 1.2 架构决策

**决策 A：先把 ANGLE 用作 Host 端可选 GLES/EGL Renderer。** 这条路径能较早验证 Host GPU、EGL Surface、纹理合成、SurfaceView 和 Capture 的接口，不依赖 Guest GLES 远程协议已经完成。

**决策 B：Guest 3D 加速必须另建 Guest↔Host Graphics Transport。** Guest 侧 GLES 命令或资源必须经过明确的虚拟设备协议到达 Host；Host 侧可以由 ANGLE 执行 GLES/EGL 工作，但 ANGLE 本身不会生成该协议，也不会自动接管 Guest 的 SurfaceFlinger。

**决策 C：Software Framebuffer 是首个可靠 fallback。** 不能因为 ANGLE Vulkan 后端初始化失败就阻止 Guest 启动或导致黑屏。

**决策 D：优先评估 Vulkan 原生 Host Renderer。** 如果 ZeroDroid 新写的 Host Renderer 只需要 Vulkan，不需要 GLES API 兼容层，则直接使用 Android Vulkan API/NDK 通常更直接；ANGLE 主要服务于 GLES 兼容需求、Guest GLES 命令执行后端或既有 GLES 渲染代码复用。Android 官方图形文档将 Vulkan 定位为 Android 首选低层 GPU API，并建议新项目直接使用 Vulkan。

---

## 2. 三种 ANGLE 部署位置：不可混淆

| 部署方式 | ANGLE 所在位置 | ANGLE 的输入 | ANGLE 的输出 | 作用和限制 |
|---|---|---|---|---|
| H：Host Renderer ANGLE | ZeroDroid APK/Native process | ZeroDroid Host GLES draw calls | Host GPU render target / Surface | 最早可实现；只渲染 Host 自己提交的图形 |
| G：Guest ANGLE | Guest Android userspace | Guest App 的 GLES/EGL | Guest 虚拟 GPU/Vulkan backend | 需 Guest 中有可用 Vulkan/GLES driver 和虚拟设备；不能单靠 APK 中的 ANGLE |
| R：Remote GLES Execution | Host Graphics Service | Guest 编码后的 GLES command stream | Host GPU texture/buffer | ANGLE 可执行 Host 端 GLES 命令，但命令序列化、资源 ID、同步和 Guest driver 需 ZeroDroid 自行实现 |

### 2.1 推荐采用的组合

- 第一阶段：H + Software Framebuffer。
- 第二阶段：Host ANGLE 做显示合成/纹理采样，Guest 仍走 Software/2D Scanout。
- 第三阶段：实现 R 路线，增加 Guest 3D 命令传输和 Host ANGLE 执行。
- 第四阶段：评估 Guest 直接使用虚拟 Vulkan 设备的路径，以及 ANGLE Guest-side backend 的可行性。
- 每条路线独立 capability gate，禁止将某一条路线成功误报成其他路线也已支持。

### 2.2 推荐的整体结构

```mermaid
flowchart TB
  subgraph GUEST["Guest Android VM"]
    APP["Guest Apps / System UI"]
    SF["SurfaceFlinger"]
    COMP["Guest Composer / Gralloc"]
    EGLG["Guest EGL / GLES"]
    VDRV["Guest Virtual GPU Driver"]
    VDISP["Guest Virtual Display / Scanout"]
    APP --> SF --> COMP
    COMP --> EGLG
    EGLG --> VDRV
    SF --> VDISP
  end

  subgraph VMM["ZeroDroid Native VMM"]
    GPUDEV["Virtual GPU Device Model"]
    CMD["Command Queue / Resource Table"]
    SCAN["2D Scanout / Frame Export"]
    GPUDEV --> CMD
    GPUDEV --> SCAN
  end

  subgraph HOST["Android Host"]
    TRANS["Frame + GPU Resource Transport"]
    ANGLE["ANGLE EGL/GLES Runtime"]
    VK["Host Vulkan Driver"]
    RENDER["Native Host Renderer / Compositor"]
    SURFACE["SurfaceView Surface"]
    CAP["Capture / Encoder / Stream"]
    TRANS --> RENDER
    ANGLE --> VK
    RENDER --> ANGLE
    RENDER --> SURFACE
    TRANS --> CAP
  end

  VDRV --> GPUDEV
  VDISP --> SCAN
  CMD --> TRANS
  SCAN --> TRANS
```

注：该图是目标架构示意。实际 Remote GLES 模式中，命令解码器和 ANGLE Context/ShareGroup 的调用关系必须在 Host Graphics Service 内定义；Guest 侧驱动不能直接访问 Host ANGLE 对象。

---

## 3. ANGLE 与 ZeroDroid 图形路径的责任边界

### 3.1 Guest 侧：Android 原生图形栈

Guest Android 的典型图形路径仍然是：

```text
App / System UI
  → EGL + OpenGL ES (or Vulkan)
  → Guest Gralloc / GraphicBuffer
  → BufferQueue
  → SurfaceFlinger
  → Composer HAL
  → Guest Kernel Display/GPU Driver
  → Virtual GPU Device
```

必须按 Android 版本和 Guest Profile 适配：
- EGL/GLES Loader 与 Guest GPU driver；
- Gralloc HAL / mapper；
- Composer HAL；
- SurfaceFlinger display composition；
- buffer format / usage / stride / modifier；
- fences / acquire-release synchronization；
- display hotplug / mode / DPI / orientation。

不能只把 ANGLE 的 `libEGL`、`libGLESv2` 放进 Guest system 分区，就声称 Guest 图形栈完成。HAL、驱动、Vulkan ICD、内核设备和协议仍需匹配。

### 3.2 Host 侧：ANGLE Renderer

Host Graphics Service 可创建 ANGLE Display / EGL Context / Surface，并负责：
- 初始化后端；
- 创建 GLES context 和共享 context；
- 纹理/Framebuffer 管理；
- shader compile/link；
- 纹理采样和合成；
- color conversion；
- resize / rotation / crop；
- GPU synchronization；
- 输出到 Native Surface 或中间 RenderTarget；
- 资源释放和 Context loss recovery。

建议 Host ANGLE 不直接持有 Activity 或 View 引用。Surface 由 Kotlin Display Controller 以短生命周期句柄 attach/detach，Native 层通过 generation token 识别重建。

### 3.3 Host Native Renderer 是否必须用 ANGLE？

不必须。应提供统一接口和多后端：

```kotlin
enum class RendererBackendKind {
    ANGLE_VULKAN,
    ANGLE_GLES,
    NATIVE_VULKAN,
    SOFTWARE
}

interface HostRenderer {
    suspend fun initialize(capabilities: RendererCapabilities)
    fun attachSurface(surface: Surface, generation: Long)
    fun detachSurface(generation: Long)
    suspend fun render(frame: HostFrameHandle)
    suspend fun capture(request: CaptureRequest): CapturedFrame
    suspend fun release()
}
```

具体后端实现：
- `AngleGlesRenderer`：Host EGL/GLES 调用通过 ANGLE。
- `NativeVulkanRenderer`：ZeroDroid 自有 Vulkan render pass。
- `SoftwareRenderer`：CPU 2D fallback。
- 后续可增加 `AngleRemoteGlesExecutor`，但它属于 Remote GLES Execution，不等同于简单 Host texture renderer。

不要在 Kotlin UI 层暴露 ANGLE 内部 EGLDisplay/EGLContext 指针。

---

## 4. Guest↔Host 图形传输：ANGLE 不会替代的关键部分

### 4.1 两条独立传输通路

**A. Scanout/2D 帧通路**

用于启动画面、桌面、系统 UI 和基本显示：

```text
Guest SurfaceFlinger / Composer
 → Guest Virtual Display
 → Guest Kernel Virtual Display Driver
 → VMM Scanout Queue
 → Host Frame Transport
 → Host Renderer
 → SurfaceView
```

**B. 3D 命令/资源通路**

用于 Guest GLES 3D 内容：

```text
Guest GLES/EGL Frontend
 → Guest Virtual GLES Driver / Command Encoder
 → VirtIO/Shared Queue
 → VMM Command Transport
 → Host Graphics Service Decoder
 → ANGLE EGL/GLES Context
 → Host GPU
 → Guest-visible Render Resource / Scanout
```

两条通路可以共享资源表、Fence 和会话标识，但必须分开定义协议。2D scanout 是首期基础；3D command transport 是后续复杂功能。

### 4.2 自研 Graphics Protocol 的最低要求

协议版本化，至少包含：

- session_id / device_id / context_id；
- command_sequence / queue_id；
- resource_id / resource_generation；
- opcode / payload_length / protocol_version；
- guest virtual address 不得直接作为 Host pointer；
- format / width / height / stride / plane / modifier；
- resource create / import / map / unmap / destroy；
- buffer submit / scanout / present；
- fence create / signal / wait / export；
- context create / destroy / reset；
- shader source/binary payload limits；
- memory budget / queue budget；
- error code / reset reason；
- capability negotiation。

协议不允许 Guest 提交任意 Host 指针、任意 FD 或未经校验的 native handle。所有资源必须由 Host Graphics Service 创建/导入并记录 owner、quota、lifetime、generation 和权限。

### 4.3 Remote GLES Execution 的实现难度

如果采用 Guest GLES 命令远程执行，必须实现完整或受限的 GLES command encoder/decoder：
- EGL display/config/context/surface 生命周期；
- GLES object namespace 和 ID 映射；
- Buffer/Texture/Renderbuffer/Framebuffer；
- Shader/Program/Uniform/Vertex Array；
- Draw/Dispatch（仅实现目标 GLES profile 的范围）；
- Query/Readback；
- GL error / context loss；
- shared context / sync object；
- command ordering / flush / finish；
- resource shadow state；
- guest/host format 和 capability negotiation。

第一版应先定义明确的 GLES 子集和 capability profile，不要宣称完整 GLES 3.x。对不支持的扩展返回受控错误，并提供 2D scanout fallback。

### 4.4 参考代码和生产依赖边界

仓库当前 upstream 清单已包含：
- ANGLE；
- gfxstream；
- virglrenderer；
- Mesa；
- SwiftShader；
- Vulkan-Headers / Vulkan-Loader。

这些项目可用于协议、架构和实现差分研究。用户的生产核心约束仍然有效：不把 QEMU/AEmulator 作为生产核心执行引擎；不能仅因某上游仓库被下载就认为它已被集成。任何复用都需单独做许可证、依赖闭包、构建、ABI 和安全审查。若不希望引入 gfxstream/virglrenderer 作为生产依赖，则只借鉴公开协议/测试思路，自行实现 ZeroDroid 设备模型与传输。

---

## 5. ANGLE Host Backend 的详细设计

### 5.1 启动与后端选择

```text
RendererController.initialize()
  → Probe Android API / ABI
  → Probe Vulkan instance/device/extensions/queue
  → Probe EGL + GLES support
  → Check ANGLE build feature set
  → Evaluate Surface format / color space / protected content
  → Select ANGLE_VULKAN
      else ANGLE_GLES
      else NATIVE_VULKAN (if selected by policy)
      else SOFTWARE
  → Create EGLDisplay
  → eglInitialize
  → Choose EGLConfig
  → Create EGLContext
  → Create EGLSurface / offscreen pbuffer
  → Verify shader compile + test frame
  → Publish RendererReady
```

说明：
- 后端优先级是策略，不是固定真理；必须按设备 benchmark 和稳定性结果配置。
- Native Vulkan 与 ANGLE Vulkan 是两种不同路径。若直接 Vulkan 实现已足够，不要为了使用 ANGLE 而增加不必要的 API 层。
- Android 系统在某些版本提供 ANGLE 作为可选 GLES driver，并不意味着普通 APK 可以任意控制系统 driver selection。产品必须通过自身打包/系统能力探测确定可用性，不能依赖 ADB global settings、Root 或用户不可控的系统配置。
- ANGLE Android 构建和运行时需要验证 EGL/GLES library、Vulkan loader、GPU driver、native window integration、ABI、依赖和设备兼容性。

### 5.2 ANGLE Context/Surface 管理

建议 Native 组件：
- `AngleInstance`：ANGLE library/runtime 生命周期。
- `AngleDisplay`：EGLDisplay 和 platform display。
- `AngleContextPool`：渲染 context / shared context。
- `AngleSurfaceBinding`：Surface / pbuffer / render target。
- `AngleResourceRegistry`：texture/buffer/framebuffer 资源表。
- `AngleFenceBridge`：EGL/GL/Vulkan/Android fence 转换。
- `AngleDiagnostics`：renderer string、vendor、version、extensions、error。
- `AngleRecoveryController`：context lost、surface lost、device lost 的恢复。

线程模型：
- UI/Main Thread：只负责 Surface 生命周期和命令发送，不执行阻塞 GL。
- Render Thread：拥有 EGLContext current 状态，串行执行 GL 命令。
- Capture Thread：执行编码/CPU readback 等耗时任务。
- VMM Thread：处理设备队列和 Guest 事件，不直接执行 UI callback。
- 所有跨线程任务使用有界队列和可取消命令。

### 5.3 SurfaceView 接入

```text
Compose VmSessionScreen
  ├─ AndroidView / SurfaceView Host
  │    └─ SurfaceHolder.Callback
  │         ├─ surfaceCreated  → attachSurface(generation)
  │         ├─ surfaceChanged  → updateViewport()
  │         └─ surfaceDestroyed → detachSurface(generation)
  ├─ Compose HUD Overlay
  └─ Session Controls
```

ANGLE 的 EGL window surface 是否能直接绑定 Android Surface，取决于所选构建、EGL platform integration 和设备驱动。必须以真实设备 PoC 验证；如果 EGL window surface 路径不稳定，可先 ANGLE render-to-texture，再由独立输出路径呈现，或选择 Native Vulkan Renderer。

Surface 销毁不能自动停止 Guest VM。每次重建分配新的 generation；旧 generation 的 frame/present 回调必须丢弃。

### 5.4 纹理合成流程

```text
Acquire Guest frame/resource
 → Validate session/resource generation
 → Wait acquire fence (non-UI thread)
 → Import texture/buffer OR upload CPU pixels
 → ANGLE render pass
 → Apply crop / rotation / scale / color transform
 → Submit to Surface
 → Signal release fence / release resource
```

第一版先用 CPU-readable RGBA 帧上传纹理，作为最容易验证的路径。之后再实现 Android HardwareBuffer / AHardwareBuffer 或 DMA-BUF 导入。只有完成 format/modifier/fence/ownership 验证，才可称为零拷贝；仅共享 FD 不等于零拷贝。

---

## 6. 实时同步、VSync 与延迟控制

### 6.1 时间戳体系

每一帧记录：
- guest_render_begin_ns；
- guest_render_end_ns；
- guest_submit_ns；
- host_receive_ns；
- host_fence_ready_ns；
- host_render_begin_ns；
- host_submit_ns；
- host_present_ns（若可可靠获取）；
- capture_start_ns / capture_end_ns。

Guest 与 Host 时钟域不能直接相减。需要定义时钟映射/offset 估算，或将端到端时间拆成各自时钟域内的阶段耗时。不能把两个不同 monotonic clock 的 timestamp 当成同一时钟。

### 6.2 帧调度

- Live Queue：低延迟、有界、允许丢弃过期帧；
- Capture Queue：截图帧独立持有；
- Recording Queue：编码队列独立、有界、可背压；
- Host VSync Scheduler：决定 present 节奏；
- Guest Frame Producer：按 Guest 自身刷新节奏生产。

统计 Guest Produced FPS、Host Presented FPS、重复帧数、丢帧数和 queue depth。Host 以 60Hz 重复显示一帧不能被计作 Guest 60 FPS。

### 6.3 Fence 策略

- acquire fence：Guest/Producer 完成写入后，Host Consumer 才能读取。
- release fence：Host GPU 不再读取后，Producer 才能复用。
- EGL sync / native fence / Vulkan semaphore 的桥接需要明确支持矩阵。
- 超时必须返回结构化错误；不能无限 wait。
- Fence wait 不得发生在 UI Thread。
- GPU device lost/context lost 后必须废弃旧 generation 和未完成资源，按策略重建。

---

## 7. 截图、录像、实时画面转发

### 7.1 三种捕获源

| 捕获源 | 捕获内容 | 推荐用途 |
|---|---|---|
| Guest Scanout Frame | Guest 最终显示帧 | 原始 Guest 截图、Guest 画面流 |
| Host Render Target | ANGLE/Native Renderer 合成后的 Guest 画面 | Host 输出质量验证、特定缩放截图 |
| Host Activity Screen | 工具栏、HUD、Guest 显示的完整应用画面 | MediaProjection 屏幕分享 |

首选 Guest Scanout Frame。不要为了截 Guest 原始画面而调用 MediaProjection 捕获整个宿主屏幕。

### 7.2 截图路径

```mermaid
flowchart TD
  A["Snapshot request"] --> B["Capture coordinator"]
  B --> C["Pin completed Guest frame"]
  C --> D["Wait acquire fence"]
  D --> E{"Readable buffer?"}
  E -->|Yes| F["CPU readback / copy"]
  E -->|No| G["ANGLE GPU readback / staging buffer"]
  F --> H["Color conversion + encode"]
  G --> H
  H --> I["Write image + metadata + hash"]
  I --> J["Release frame/resource"]
```

ANGLE 可以参与 GPU render target 的 readback/转换，但截图编排、帧固定、文件保存、元数据、hash 和生命周期由 Capture 模块负责。截图任务不能锁住 Live Queue 或无限占用 Guest Buffer。

### 7.3 录像

推荐：
- ANGLE/Native Renderer 将 Guest frame 合成到 encoder input Surface 或可编码 buffer；
- Android MediaCodec 硬件编码；
- MediaMuxer 写 MP4；
- 独立 Recording Queue；
- 处理编码器过载、磁盘不足、热降频和后台限制；
- 音频待 Guest Audio Backend 完成后单独做音视频时间戳同步。

ANGLE 不是视频编码器，不负责 MP4 muxing。

### 7.4 实时画面转发

```text
Guest Scanout
 → Capture Frame Scheduler
 → Color/Size Conversion
 → MediaCodec Encoder
 → Stream Transport
 → Remote Viewer
```

需要认证配对、会话授权、TLS/安全传输、带宽限制、码率控制、断线重连和用户可见停止开关。ANGLE 可参与图像预处理/合成，但不负责网络协议或远程会话安全。

### 7.5 VM Runtime Snapshot

ANGLE 资源状态（context、GPU resource、fence）只是 VM 设备状态的一部分。完整 VM Snapshot 仍需 VMM 保存 vCPU、RAM、虚拟设备状态、COW 磁盘 generation 等。ANGLE framebuffer screenshot 不能作为 VM 可恢复快照。

---

## 8. Material 3 Activity UI 设计

### 8.1 运行页面：Portrait

```text
┌──────────────────────────────────────┐
│ ‹ VM Session         ⋮               │
│   Android Guest · ANGLE/Vulkan       │
├──────────────────────────────────────┤
│ ● RUNNING    Display 0   GPU Ready   │
│                                      │
│   ┌──────────────────────────────┐   │
│   │                              │   │
│   │      Guest Android           │   │
│   │                              │   │
│   │      SurfaceView             │   │
│   │      ANGLE / Native Renderer │   │
│   │                              │   │
│   └──────────────────────────────┘   │
│                                      │
│ Guest 58 FPS  Host 60 FPS  21 ms     │
├──────────────────────────────────────┤
│ [Pause] [Snapshot] [Record] [⛶]      │
├──────────────────────────────────────┤
│ Graphics Diagnostics                │
│ Backend       ANGLE Vulkan           │
│ GPU           Device-reported name   │
│ EGL / GLES    Detected version       │
│ Queue         1 / 3                  │
│ Dropped       0.2%                   │
│ Fence wait    0.8 ms                 │
│ Capture       Idle                   │
└──────────────────────────────────────┘
```

### 8.2 Graphics Settings

- Renderer: Auto / ANGLE Vulkan / ANGLE GLES / Native Vulkan / Software；
- Guest graphics mode: 2D Scanout / Remote GLES（能力可用才显示）；
- Guest Resolution / DPI / Refresh target；
- Pixel Format / Color Space；
- VSync / queue depth / low-latency mode；
- Screenshot source；
- Recording FPS / resolution / bitrate；
- Debug overlay；
- shader cache policy；
- renderer reset / diagnostic export。

不能把未经探测的后端作为可选项展示；不可用选项显示禁用原因和 capability probe 结果。

### 8.3 Diagnostics 页面

- ANGLE version / source revision；
- EGL vendor/version；
- GL renderer/version/extensions；
- Vulkan physical device / API version / extensions；
- selected backend / fallback reason；
- surface generation；
- context lost / device lost count；
- frame timings；
- buffer imports / readback count；
- fence timeout count；
- shader compile/link errors；
- Guest graphics device protocol version；
- Guest HAL/Composer profile。

---

## 9. Kotlin / C++ / Native 模块规划

目标路径（新增前核对 Gradle/CMake 现有模块）：

```text
core/graphics-api/
  RendererBackendKind.kt
  RendererCapabilities.kt
  HostRenderer.kt
  GuestGraphicsSession.kt
  GuestFrameInfo.kt
  GuestGraphicsEvent.kt
  DisplaySurfaceBinding.kt

core/graphics-angle/
  AngleRenderer.kt
  AngleRendererConfig.kt
  AngleDiagnostics.kt
  AngleCapabilityProbe.kt

core/graphics-vulkan/
  NativeVulkanRenderer.kt
  VulkanCapabilities.kt

core/graphics-transport/
  GraphicsProtocol.kt
  GraphicsResource.kt
  GraphicsQueue.kt
  GraphicsFence.kt
  ScanoutController.kt

core/capture/
  CaptureCoordinator.kt
  SnapshotController.kt
  RecordingController.kt
  StreamController.kt
  CaptureMetadata.kt

app/.../session/
  VmSessionActivity.kt
  VmSessionScreen.kt
  VmDisplaySurface.kt
  VmGraphicsHud.kt
  VmGraphicsSettingsScreen.kt
  VmGraphicsDiagnosticsScreen.kt

native/graphics/angle/
  angle_instance.cpp
  angle_display.cpp
  angle_context.cpp
  angle_surface.cpp
  angle_resource_registry.cpp
  angle_fence_bridge.cpp
  angle_diagnostics.cpp

native/graphics/renderer/
  renderer_factory.cpp
  native_vulkan_renderer.cpp
  software_renderer.cpp
  frame_compositor.cpp
  frame_scheduler.cpp

native/graphics/transport/
  graphics_protocol.cpp
  command_decoder.cpp
  resource_table.cpp
  scanout_queue.cpp
  fence_manager.cpp

native/jni/
  graphics_renderer_jni.cpp
  graphics_transport_jni.cpp
  capture_jni.cpp

tests/graphics-angle/
tests/graphics-transport/
tests/graphics-renderer/
tests/capture/
```

### 9.1 JNI 原则

- 只暴露 opaque handle，不暴露 EGLDisplay/EGLContext/GL object 原始指针给 Kotlin。
- JNI 函数必须校验 session id、generation 和 handle 状态。
- 所有 Native handle 有 RAII owner。
- EGL/GL 调用只在 renderer thread。
- Java Surface 通过受控 JNI 生命周期传入；surface destroyed 后释放对应 EGLSurface。
- Native 回调不持有 Activity 引用。
- 错误码结构化，不只返回 bool/string。

### 9.2 Native build

ANGLE 上游采用 GN/Ninja/depot_tools 工作流。ZeroDroid 应将 ANGLE 作为独立 pinned upstream build，不直接把整个 ANGLE 源码散落进 app 模块。构建流程：
1. 固定 ANGLE commit 和 DEPS dependency revisions；
2. 使用 GN 生成 Android ARM64 target；
3. 明确启用 Vulkan/GLES 所需后端，关闭不需要的 D3D/Metal/桌面后端；
4. 使用匹配 Android NDK/Clang/sysroot；
5. 输出所需共享库/静态库与 headers；
6. 记录 ABI、API level、GN args、toolchain、license；
7. 通过 Gradle externalNativeBuild/CMake 或预构建 artifact 导入；
8. 对不同 Android ABI 分开产物和符号；
9. 检查动态依赖、SONAME、JNI load order 和 Vulkan loader；
10. 运行 ANGLE 自带测试和 ZeroDroid integration tests。

不能假设 ANGLE 的 GN build 可直接由 CMake 编译；推荐独立 GN/Ninja build + 明确 artifact boundary。

---

## 10. upstream 固定、许可证与供应链

仓库当前 `sources/upstream-repositories.tsv` 已存在 `angle` 条目，clone URL 指向 Chromium Gitiles。下一步应：
- 保留原有唯一条目，不重复添加；
- 记录准确 ANGLE commit SHA；
- 同步保存 `DEPS` 所需依赖的 revision/来源；
- 检查 import workflow 是否完整处理 depot_tools、gclient sync 和依赖下载；
- 对每个依赖生成 SOURCE_LOCK；
- 记录 ANGLE LICENSE、third-party notices 和依赖许可证；
- 记录 build flags 与编译器版本；
- 生成产物 SBOM；
- 定期更新并跑 ANGLE conformance/integration regression。

注意：只 clone ANGLE 主仓库而未同步 DEPS 依赖，不等于具备可构建的 ANGLE source tree。ANGLE standalone build 文档要求 Python、depot_tools、gclient、GN 和 Ninja 工作流。

---

## 11. 安全与隔离

Guest Graphics 输入是 Guest 控制的非可信数据。Host Graphics Service 必须：
- 验证协议版本、opcode、长度、索引、资源尺寸和乘法溢出；
- 限制每 Session GPU memory / object / context / queue 数量；
- 对 shader source、binary、command stream 做大小和执行时间限制；
- 不允许 Guest 传入 Host 指针；
- 对 FD/HardwareBuffer 进行 owner/session/generation 验证；
- 防止 stale handle、double free、use-after-free；
- GPU reset 后清空旧 generation；
- 将每 VM graphics context/resource namespace 隔离；
- 不把 Host 私有 buffer、窗口或其他 VM 资源暴露给 Guest；
- 提供 GPU watchdog、context reset 和错误日志脱敏；
- 默认不授予 Guest 对宿主设备任意访问权限。

ANGLE 是图形 API 实现，不应被当成 Guest 隔离边界。隔离由 VMM、进程权限、资源句柄验证和协议设计共同实现。

---

## 12. 性能策略与指标

指标：
- Guest render FPS；
- Guest scanout FPS；
- Host presented FPS；
- frame queue depth；
- command decode time；
- ANGLE CPU submit time；
- GPU execution time（可获取时）；
- fence wait；
- texture import/upload/readback time；
- frame end-to-end stage latency；
- dropped/repeated frames；
- shader compile cache hit/miss；
- GPU memory usage；
- capture encode time；
- thermal throttling / GPU reset。

优化顺序：
1. 先消除多余 CPU copy；
2. 再降低 queue/fence 等待；
3. 再使用 HardwareBuffer/DMABUF import；
4. 再做 shader/texture cache；
5. 再做异步 readback；
6. 最后才调高帧率/分辨率。

目标数据必须来自真实设备测试，不可把理论性能写成已达到。至少测试 Mali、Adreno、PowerVR/其他可用 GPU 家族及软件 fallback（按设备可得性）。

---

## 13. 分阶段实施路线

| 阶段 | 工作 | 验收 |
|---|---|---|
| A0 | 固定 ANGLE revision、DEPS、GN args、许可证与 Android ABI | 可复现构建；生成 source lock |
| A1 | ANGLE Android ARM64 standalone build PoC | 加载 EGL/GLES；输出 renderer/version；运行 ANGLE sample |
| A2 | Host ANGLE + SurfaceView | Native renderer 在 Activity Surface 上稳定绘制测试图 |
| A3 | Host Software Framebuffer + ANGLE compositor | Software Guest 帧上传 ANGLE texture 并实时呈现 |
| A4 | Snapshot / MediaCodec recording / Stream | 截图与录像独立队列，不阻塞实时显示 |
| A5 | Guest Virtual Display + Scanout transport | 真实 Guest Kernel 输出帧到 Host |
| A6 | Guest Gralloc/Composer/SurfaceFlinger | 真实 Android Boot Animation 和 Launcher 可见 |
| A7 | Remote GLES protocol + Guest driver + ANGLE executor | Guest GLES workload 在 Host ANGLE 执行；通过 conformance subset |
| A8 | Buffer sharing / native fence / zero-copy evaluation | 证明跨边界共享、同步、无泄漏；否则保留 copy fallback |
| A9 | Multi-session isolation / GPU reset / long-run | 多 VM 隔离、2h soak、错误恢复通过 |

### 13.1 关键测试

- ANGLE Vulkan backend 不可用时是否回退；
- Host 只有 GLES 时是否回退；
- Activity 旋转/Surface destroy-create；
- Guest 分辨率变化；
- Guest 产生快速连续帧；
- GPU fence timeout；
- EGL_CONTEXT_LOST / EGL_BAD_SURFACE；
- Vulkan device lost；
- shader compile/link failure；
- Capture 同时截图/录像；
- encoder 过载；
- VM pause/resume/shutdown；
- 多 VM 共享 Host GPU 的资源隔离；
- Guest 提交 malformed command；
- Native memory / GPU resource 泄漏；
- 设备热降频和低内存。

---

## 14. 与现有 Guest Display Activity 规划的关系

本文件是 `docs/architecture/guest-display-runtime-session-activity-plan.md` 的图形后端扩展，二者关系如下：

- 原文档：定义 Activity、Guest 启动状态机、SurfaceView、帧传输、Capture、输入、UI、生命周期。
- 本文档：定义 ANGLE 角色、Host/Guest 部署位置、Remote GLES 传输、EGL Context、GPU 资源和同步、ANGLE 构建、隔离和阶段验收。

必须同时满足两份文档的接口契约。原计划中的 Software Framebuffer、VirtIO/Guest Display 和 Native Renderer 仍保留；ANGLE 是可选后端/执行组件，不替代这些模块。

---

## 15. 官方参考

- ANGLE upstream：<https://chromium.googlesource.com/angle/angle>
- ANGLE README：<https://github.com/google/angle/blob/main/README.md>
- ANGLE Development Setup：<https://github.com/google/angle/blob/main/doc/DevSetup.md>
- Android Graphics / Vulkan overview：<https://developer.android.com/games/develop/vulkan/overview>
- Android AOSP ANGLE mirror：<https://android.googlesource.com/platform/external/angle/>
- Android Graphics Architecture：<https://source.android.com/docs/core/graphics/architecture>
- Android SurfaceFlinger / WindowManager：<https://source.android.com/docs/core/graphics/surfaceflinger-windowmanager>
- VirtIO specification：<https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html>

官方资料表明 ANGLE 是 GLES/EGL 的图形 API 实现和转换层；Android 15+ 系统提供可选 ANGLE GLES-on-Vulkan 层，但应用是否能使用系统 ANGLE 受平台策略控制。新 Host renderer 若无 GLES 兼容需求，应优先评估直接 Vulkan。实施时需按 pinned ANGLE revision 重新核对功能矩阵，不能只依赖 README 的概览表。

---

## 16. Definition of Done

- [ ] ANGLE commit、DEPS、GN args、toolchain、ABI 可复现锁定；
- [ ] ANGLE Android ARM64 artifact 构建成功并可在目标设备加载；
- [ ] ANGLE Host Renderer 可 attach/detach SurfaceView 并恢复；
- [ ] Software Framebuffer 经 ANGLE compositor 显示真实动态帧；
- [ ] Guest Virtual Display/Scanout 独立于 ANGLE；
- [ ] Guest/Host frame sequence、timestamp、fence、ownership 可追踪；
- [ ] Screenshot/Recording/Stream 与 Live Queue 隔离；
- [ ] GPU 不可用时可回退 Software；
- [ ] Guest Remote GLES 若实现，需通过声明的 GLES profile conformance tests；
- [ ] 所有 Guest GPU resource 按 VM/session 隔离；
- [ ] GPU reset/context lost 有恢复策略；
- [ ] 性能数据来自目标设备实测；
- [ ] SOURCE_LOCK、SBOM、license notices 和 CI 结果归档。

**最终验收：** 在明确支持的 Android Host 设备上，ZeroDroid 可以用 ANGLE 或 Native Vulkan 将真实 Guest Android 图形输出合成到 Session Activity；实时显示、截图、录像和转发拥有独立、可观测、可恢复的数据通路。Guest Android 图形栈的启动和画面输出必须来自真实 Guest Kernel、Composer/SurfaceFlinger 和虚拟显示设备，不能用预制图片或 Host 自绘 UI 代替。
