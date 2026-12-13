# AEmulator-Plus 原生 C/C++ 核心源码审计（进行中）

> 状态：阶段性源码审计，不代表 348 个生产源码/头文件已全部逐行阅读。  
> 上游快照：`somerandomusernam2/AEmulator-Plus`  
> 固定提交：`98576099b268ccd6fc6c4cce848b77b8e6c71da6`  
> 审计基准：该提交的 Git tree `7e6c766d1d02ff4ca75e8403ccb8ed838f761c60`。

## 1. 审计边界与可复核文件总量

通过 GitHub Git Trees API 对固定提交执行 recursive tree inventory，返回 `truncated=false`，树内共 5,809 个条目。按 `.c/.cc/.cpp/.cxx/.h/.hh/.hpp/.hxx/.S/.s` 扩展名筛选 `native/`：

| 分类 | 文件数 | 说明 |
|---|---:|---|
| C/C++/汇编源文件及头文件总数 | 725 | 含生产代码、测试代码和 vendor |
| 生产代码候选（排除 tests 与 third_party） | 348 | 本轮“核心源码”逐文件审计的主要目标集合 |
| third_party 下的 vendored 文件 | 296 | 需单独追溯原项目、版本、许可证与本地补丁 |
| tests 下的测试文件 | 81 | 用于验证行为，不能当作运行时生产实现 |

注意：分类按路径规则统计，不等于人工确认每个文件的实际用途；例如某些测试夹具可能位于 tests 之外，某些 vendored 源码可能没有 third_party 路径。后续逐文件审计需按构建脚本重新核对。

生产候选文件数量较大的目录：

| 目录 | 文件数 |
|---|---:|
| native/guest64 | 126 |
| native/qemu_kk_new_aemuplus | 48 |
| native/guestshim | 25 |
| native/archive | 15 |
| native/x86_64 | 14 |
| native/aemu_selinux | 13 |
| native/glbridge | 8 |
| native/vkbridge | 8 |
| native/revue-shims | 7 |
| native/camerahal-legacy | 6 |
| native/camerahal-n64 | 6 |

## 2. 先给出架构结论：Plus 有多条不同运行路径，不能混为“虚拟机”

### 2.1 32 位 ARM 固件：QEMU 8.2.4 linux-user 路径

`native/qemu_kk_new_aemuplus/README.md` 明确说明：

- 该目录只保存对 QEMU 8.2.4 的修改补丁和新增源文件，不包含完整 QEMU 源码。
- 基础源码来自 QEMU v8.2.4 archive，README 给出 SHA-256：`f446b29757094234c7a766a47af3d35a93d62d331f03befffd2e969d1c05ea56`。
- `patches/*.patch` 必须按顺序应用到 pristine QEMU 8.2.4。
- `src/*` 是复制到 QEMU `linux-user/` 的新增文件。
- `src-target/i386/target_proc.h` 替换 QEMU 对应文件。
- README 将该路径称为 translator，输出库名包括 `libqemu_aemuplus_arm.so` / `libqemu_aemuplus_x86.so`。

该目录当前有 111 个编号补丁（编号并非连续）及 48 个 C/C++/头文件条目。它是修改过的 QEMU 用户态执行/系统调用模拟层，不是 Guest Kernel，也不是 KVM/AVF 虚拟机。Guest 进程的 Linux/Android 内核接口由 QEMU linux-user 与新增的设备/系统调用模拟层拼装出来。

**ZeroDroid 适用性：** 仅作为兼容层、Binder 协议、系统调用边界和故障诊断的研究材料。ZeroDroid 的生产运行时禁止引入 QEMU/AEmulator，因此该执行引擎及其二进制不能成为 ZeroDroid 的运行依赖或回退路径。

### 2.2 ARM64 固件：native guest64 路径

`native/guest64/37/run64.c` 文件头明确写明：它在 ARM64 手机上原生运行固件自己的 ARM64 程序；Guest 保留自己的 linker 和 bionic。runner 通过 seccomp filter 把需要呈现 Guest 世界的系统调用送入 SIGSYS handler，并将路径、身份、ashmem、exec 等重定向到镜像根目录。代码还明确说明：从映像映射区 `IMAGE_BASE` 执行的系统调用可通过过滤器，由 handler 直接与宿主内核交互。

这意味着：
- ARM64 Guest 程序本身在宿主 ARM64 CPU 上原生执行，不是 CPU 指令全量模拟。
- Guest 程序、runner 与宿主共享同一个 Linux 内核和进程/内存/调度基础设施；隔离依赖进程、seccomp、路径重定向、权限模拟及各项拦截的完整性。
- 它没有独立 Guest Kernel、Stage-2 地址转换、虚拟 GIC 或 hypervisor VM boundary。
- `isaemu.h` 仅补齐部分 ARMv8.2 指令（LRCPC/LSE/DotProd 等），由 SIGILL handler 识别后模拟，不是完整 CPU emulator。

**ZeroDroid 适用性：** 可研究 seccomp syscall interception、Guest rootfs 路径隔离、Binder 用户态协议、ISA feature fallback、进程身份/SELinux 兼容层；不能将其描述或复用为真正的 Guest Kernel VM。

### 2.3 图形路径：glbridge 是用户态 GLES 命令桥

`native/glbridge/guest.c` 与 `host.c` 描述的机制是：
- Guest 侧将 GLES 调用编码成命令流，经 Unix domain socket 发送。
- 每个绘制线程对应一个 socket 连接和宿主侧服务线程。
- Host 侧在手机 GPU 上创建真实 EGL/GLES 3 context，并在该 context 中重放命令。
- Guest 侧对 EGL/GLES context 进行路由；部分上下文仍交给固件内的 SwiftShader，GLES 1 由兼容层/着色器路径处理。
- `eglSwapBuffers` 在桥接上下文中进入 `bridge_swap`；Host 的 JNI 层创建监听 socket、接收连接、创建 detached worker，并绑定当前 GLES context。
- Guest 侧还处理 YUV NV21/YV12 转 RGBA，再走图像传输路径。

这是自定义 GLES command transport/host GPU bridge，不是 ANGLE 本身，也不等同于完整 Android Composer/BufferQueue 虚拟化。协议、缓冲区所有权、同步、跨进程凭据、socket 生命周期和图像格式必须单独审计。

## 3. 已阅读的关键实现及源码结论

以下是已读取源码内容并梳理其主要实现职责的文件。此列表不是最终全量清单；后续仍需对其余生产文件逐个完成函数级阅读、构建引用核对和来源比对。

### 3.1 QEMU linux-user 扩展

| 文件 | 已确认职责与关键机制 |
|---|---|
| `native/qemu_kk_new_aemuplus/src/guest_binder.c` | 在 QEMU 内模拟 Guest `/dev/binder`。Guest 端 socketpair 与 Binder daemon 通信；处理线程会话、事务、缓冲区、对象偏移、文件描述符传递、32/64 位 Binder 数据布局转换、Guest 地址 g2h/h2g 与 target_mmap。文件头明确标注其为加到修改版 QEMU 的新增文件，并注明来自 ISTRATII_TECH SENSES 项目。 |
| `guest_ashmem.c` | 在 QEMU syscall/device 层截获 `/dev/ashmem`，实现 ioctl、mmap 保护与区域追踪。其注释解释了单纯 LD_PRELOAD 无法覆盖 dlopen 加载的 HAL 直接打开设备的缺口。 |
| `guest_fb.c` | 模拟 framebuffer ioctl 几何信息，默认 480x800 RGB565，可由固件配置覆盖；处理页切换和设备私有 ioctl。它是对普通文件无法响应 framebuffer ioctl 的兼容层，不是独立虚拟显示设备。 |
| `guest_input.c` | 模拟旧版 Android 输入设备；显式处理 32 位 `input_event` 大小、Type-A 多点触控协议和 Guest 地址 ioctl。 |
| `guest_alarm.c` | 模拟 `/dev/alarm`；使用 memfd 识别设备 fd，维护宿主侧 timer/等待状态，并将 ioctl 参数按 Guest 地址处理。 |
| `guest_fwinit.c` | 让固件原生 `/init` 在没有 Guest Kernel 的情况下启动；按需合成设备节点、proc 文件、emmc 信息、属性服务通信日志、重启日志和 kmsg 等内核可见表面。代码以 `GUEST_FWINIT=1` 为开关。 |
| `guest_fs.c` | 伪造 Guest statfs、部分 proc 文件、quota/cgroup 信息与旧固件 framebuffer wait 节点；目的是让旧 Android 服务看到预期的分区/内核视图。 |
| `guest_net.c` | 在 netlink socket/bind 因宿主权限失败时替换为 socketpair，模拟部分 RTM_GETLINK/GETADDR dump/ACK，管理 fd 与 peer，并重定向 DNS/HTTP。该实现不等于完整网络栈或真正内核 netlink。 |
| `guest_selinux.c` | 为旧 Guest init 模式合成 selinuxfs/proc attr/xattr/SO_PEERSEC 表面；文件头直接说明其 permissive “allow” 模式，不是宿主内核中的真实 SELinux LSM。 |
| `guest_proc.c` | 过滤 proc/task 视图，让 Guest 只看到自己的线程，并隐藏 runner/stand plumbing fd。 |
| `guest_ids.c` | 在用户态维护 Guest uid/gid/groups/capability 视图和进程身份操作；它不是创建独立内核凭据命名空间。 |
| `guest_pagelog.c` | 跟踪 Guest 可执行页与写后执行/代码页变化，提供诊断和可选 no-TCG-optimizer 行为。 |
| `guest_trace.c` / `guest_kill.c` | 为 Guest 执行与信号/进程终止提供诊断轨迹；不改变其本质上仍是 QEMU 用户态执行的事实。 |
| `aemusel_client.c` / `aemusel_sockclass.c` | SELinux daemon 的 Unix socket RPC client 与 socket class 映射；供 daemon 端安全决策接口使用。 |

### 3.2 Guest shim

| 文件 | 已确认职责与风险边界 |
|---|---|
| `native/guestshim/aemushim.c` | ARM32 Guest 的 LD_PRELOAD libc shim，使用 `-nostdlib`/raw syscall 思路，处理被宿主 seccomp 拒绝的 mount/reboot 等接口、脚本 shebang exec、路径/存储/proc 视图及 Binder ioctl 顺序兼容。注释明确说明 mount 等接口可能直接返回成功但不真正执行挂载。必须区分“让旧系统服务继续运行”与“真的获得了内核能力”。 |
| `binderguard.c` | 可选的 Binder ioctl 观察/修复层；默认不预加载，只有 VM 发生指定 Binder daemon 故障并由应用启用时才工作。仅检查 `BINDER_WRITE_READ`，并将其他 ioctl 转交给已有 shim。 |
| `crash.c` | Guest 轻量 crash reporter；在信号处理器中记录寄存器、故障地址和可执行映射中的返回地址，不等价于完整 ptrace debuggerd。 |
| `recshim.c` | 面向 Recovery/TWRP/OrangeFox 的 preload shim：mount 返回成功、合成 mount 表、模拟 evdev ioctl、将 reboot 转发宿主。其“mount success”不是 mount namespace 或真实挂载。 |
| `ashmem.c` | 以 memfd_create 或 `/dev/ashmem` fallback 实现旧 libcutils ashmem API 的小型 shim。 |

### 3.3 native ARM64、Binder 与 HIDL

| 文件 | 已确认职责与限制 |
|---|---|
| `native/guest64/37/run64.c` | ARM64 native runner：自行实现基础 libc 函数/raw syscall、路径归一化与 rootfs 重定向、seccomp/SIGSYS 处理、设备和 proc 视图、Guest uid/gid、网络与 Binder 等接口；不是 Guest Kernel。 |
| `native/guest64/37/start.S` | 提供 `_start`、raw syscall `sc` 和切换到 Guest entry/stack 的汇编入口。 |
| `native/guest64/37/bclient.c` | 在 Guest 进程内把 Binder ioctl 转换为发往 binderd64 的 socket 消息；包括 Binder 32/64 bit transaction 转换、对象/FD 处理和 mmap buffer。 |
| `native/guest64/37/binderd.c` | 单线程 epoll 用户态 Binder daemon；维护 node/ref/transaction/death notification/looper 状态。每个 Guest 线程使用独立 SOCK_SEQPACKET 连接。它不是宿主 Binder 驱动，也不是独立 Guest Kernel Binder driver。 |
| `native/guest64/37/hwservicemanager.c` | 为 Android 15–17 部分镜像提供 HIDL ServiceManager 兼容实现；成为 hwbinder context manager，解析 VINTF manifest，处理 get/add/list/notification/death 等。源码注释明确列出未实现项：lazy HAL start、SELinux checks、部分 @1.2 callbacks、getDebugInfo。 |
| `native/guest64/isaemu.h` | 处理部分较新 ARMv8 指令在旧 CPU 上触发的 SIGILL；使用原子操作模拟 LSE 等指令，覆盖范围是明示的指令子集，不是全 ISA emulator。 |
| `native/guest64/selinux64.h` | native runner 到 aemuseld 的无 libc RPC client；将 selinuxfs、proc attr、security xattr、SO_PEERSEC、exec domain transition 等请求转给 daemon。 |

### 3.4 SELinux 用户态实现

`native/aemu_selinux/README.md` 和以下实现表明，Plus 另有比旧 QEMU permissive shim 更完整的用户态 SELinux compatibility service：

- `src/aemusel.c`：policydb、SID/context、AVC、权限计算、task transition、inode labels、xattr、socket label 等核心逻辑。
- `src/aemusel_server.c`：Unix socket server、RPC dispatch、每客户端连接线程。
- `src/aemuseld.c`：单次启动的 SELinux daemon、selinuxfs 占位目录生成与 policy generation 管理。
- `third_party/libsepol`：解析 Android binary policy 并提供 policydb/security-server 逻辑，README 标注 LGPL-2.1-or-later。
- `guest64/selinux64.h`：native ARM64 runner 的 seccomp syscall forwarding adapter。

README 明确写明：真实 SELinux 在内核中；该项目将策略决策放在用户态 daemon，通过引擎转发必要的系统调用/文件操作来模拟内核接口。支持 permissive/enforcing/disabled 模式，但也明确列出尚未完成：文件创建时的标签覆盖不完整、内核 per-syscall checks 未完成、Android 8–9 split CIL policy 未支持。由此不能推断它与真正的内核 LSM 具有相同的强制边界；实际强制能力取决于引擎是否完整覆盖所有入口。

### 3.5 图形、HAL 和设备桥接

| 文件 | 已确认职责 |
|---|---|
| `native/glbridge/guest.c` | Guest EGL/GLES 路由、命令编码、线程 socket、buffer/texture/image 传输、swap 同步及 YUV 转换。 |
| `native/glbridge/host.c` | Host GLES 3.0 执行端；JNI `nativeStart` 初始化 EGL、创建 Unix listener、为每条绘制连接创建 worker/context；`nativeSurface` 接收 Android Surface。 |
| `native/audiohal/audio_hal.c` | 旧 Android 4.2–4.4 audio HAL；PCM16 stereo 48 kHz 通过 FIFO `/dev/eac` 输出，麦克风经 `/dev/aemu_mic` socket 输入；接口结构按旧版 AOSP ABI 手写。 |
| `native/audiohal/audio_hal_v2.c` | Android 11 LP64 legacy audio HAL；用 `aemu_audio_abi.h` 和 static asserts 固定 ABI offsets，FIFO 输入/输出、CLOCK_MONOTONIC 绝对 deadline，限制阻塞和丢帧。 |
| `native/camerahal/camera_hal.c` | AEmulator 自有 HAL1 camera；宿主摄像头参数/帧通过 CAM2 transport 传递，Guest 侧提供 preview/video/still callbacks 与 NV21/I420 转换；不包含 vendor sensor driver。 |
| `native/sensorhal/sensors_hal.c` | 旧版 Sensor HAL ABI；通过 Unix socket 查询宿主桥接提供的 sensor 列表、activate/delay/poll。 |
| `native/hwcomposer/hwcomposer.c` | Guest HWC2/MediaTek HWC adapter 兼容实现；源码注释记录 vendor descriptor、vector ABI 等修复；通过 framebuffer/缓冲区路径呈现。 |
| `native/hwc1fb/hwc1fb.c` | Jelly Bean/KitKat framebuffer-only 场景的 HWC 1.1 兼容层，提供软件 VSync 线程，让 SurfaceFlinger 正常走 HWC 路径。 |

## 4. 当前最重要的工程判断

1. **不能把 AEmulator Plus 的 ARM64 native runner 称为 VM。** 它在宿主内核上运行原生 Guest ELF，隔离依赖用户态 syscall mediation 和 seccomp；与 AVF/pKVM/KVM/Gunyah 的硬件虚拟化边界完全不同。
2. **Binder daemon 只是用户态 Binder 协议实现。** Unix socket transport + 用户态对象/事务表并不能创建新的 Binder kernel namespace 或 VM 安全边界。
3. **SELinux daemon 不是内核 LSM。** 即使能解析二进制 policy 并计算 AVC，也只有引擎实际代理的操作才能被它强制；直接漏过 seccomp/runner hook 的 syscall 不受该 daemon 控制。
4. **图形 bridge 不是 ANGLE。** 它是自定义 GLES API 编码和 Host GLES 3 replay，必须审计协议完整性、GL state、同步、buffer 生命周期和跨线程/进程边界。
5. **大量“返回成功”的兼容层并未执行真实系统操作。** mount/umount、部分 netlink、设备节点、SELinux、framebuffer ioctl 等都可能只是 Guest 观察到的模拟结果。要按每个 API 的副作用、状态一致性和失败语义逐项验证。
6. **QEMU 上游源码不在这个目录。** 当前仓库保存 QEMU 8.2.4 patch/new-source overlay；任何“完整阅读了 QEMU 核心源码”的结论都不成立，除非再取得与 SHA 对应的 QEMU v8.2.4 pristine tree 并对 113 个 patch 做应用后差异审计。

## 5. 尚未完成的逐文件工作

以下工作必须继续，不能用目录级描述代替：

- [ ] 对 348 个生产候选文件建立逐文件表：路径、字节数、blob SHA、构建目标、被谁调用、职责、上游来源、许可证、审计状态。
- [ ] 对 `guest64/21..37/run64.c` 做版本差异聚类，找出重复文件、每版独有变更和关键安全修复；不能把 16 份文件当作同一份。
- [ ] 阅读 `native/qemu_kk_new_aemuplus/patches/0001..0113` 每个补丁，确认修改的 QEMU 文件、syscall 语义变化、风险和是否与新增 `src/*` 一致。
- [ ] 获取精确 QEMU v8.2.4 源码树，应用111 个补丁，检查补丁是否可干净应用、是否有遗漏/顺序依赖，并对改动文件做完整 diff。
- [ ] 审计 `native/glbridge` 的完整协议定义和生成器 `gen.py`，比对 guest/host opcode、长度、状态同步、错误回传及大块内存传输。
- [ ] 审计 `native/vkbridge`、`native/gralloc*`、`native/bcmgpu`、`native/sfv3d`，明确它们是否进入正式构建、各自的 API 覆盖率和上游来源。
- [ ] 审计 `native/aemu_selinux/third_party/libsepol` 的原始版本、`PATCHES.md`、本地 patch 和 LGPL 合规；对照 stock libsepol 的 policydb 行为。
- [ ] 审计音频/相机/传感器/HWC/GNSS/Radio/Keymaster 等 HAL ABI，分别比对 AOSP/HIDL/AIDL headers 与源码中手写 ABI 结构。
- [ ] 检查所有生产目标的 build script、NDK/Zig flags、链接依赖、输出 ABI、是否存在未从源码构建的预编译资产。
- [ ] 为每个核心模块编写可复现测试和失败语义测试；尤其是 path traversal、fd reuse、SCM_RIGHTS、fork/exec、seccomp filter coverage、Binder transaction/object offsets、GL protocol malformed packet。

## 6. 已核验的关键源码入口

固定上游提交中的关键文件可从以下目录查看：

- `native/qemu_kk_new_aemuplus/README.md`
- `native/qemu_kk_new_aemuplus/patches/`
- `native/qemu_kk_new_aemuplus/src/`
- `native/guest64/21/` 至 `native/guest64/37/`
- `native/guestshim/`
- `native/glbridge/`
- `native/aemu_selinux/`
- `native/audiohal/`
- `native/camerahal/`
- `native/sensorhal/`
- `native/hwcomposer/`

本文件记录的是已经从源代码/构建说明中确认的事实和明确列出的待审计项。没有逐文件完成的部分会保持“未审计”，不以 README、文件名或推测补齐结论。


---

## 7. 第二阶段：Vulkan bridge、gralloc、图形兼容层与 AIDL Camera

> 本节继续基于固定上游提交 `98576099b268ccd6fc6c4cce848b77b8e6c71da6` 的实际源码。已逐项读取下列文件或其关键完整实现段；仍不代表 348 个生产候选文件全部完成。

### 7.1 Vulkan bridge：不是“把 Vulkan 直接透传给 GPU”，而是用户态远程 Vulkan ICD

本阶段已阅读：

- `native/vkbridge/wire.h`
- `native/vkbridge/gen.py`
- `native/vkbridge/g_ops.h`
- `native/vkbridge/g_codec.h`
- `native/vkbridge/g_chain.h`
- `native/vkbridge/g_guest.h`
- `native/vkbridge/g_host.h`
- `native/vkbridge/guest.c`
- `native/vkbridge/host.c`
- `native/vkbridge/build-guest-zig.sh`
- `native/vkbridge/build-host-zig.sh`
- `native/vkbridge/tests/hostmain.c`
- `native/vkbridge/tests/run-desktop.sh`
- `native/vkbridge/STATUS.md`

**代码结构与职责**

| 文件 | 实现职责 |
|---|---|
| `wire.h` | Guest/Host 共用 wire protocol。8 字节消息头（opcode + payload length），32-bit 对齐序列化，64-bit handle/size 用两个 32-bit word；支持 SCM_RIGHTS 传 FD；定义协议版本 4、最大消息 256 MiB、最大数组计数 2^22、解码 arena 上限 512 MiB。 |
| `gen.py` | 从 Khronos `vk.xml` 生成 opcode、结构体 encoder/decoder、Guest 入口和 Host decoder。文件头明确写明生成基于 Vulkan-Headers 1.4.369；手写处理 pNext、memory mapping、实例/设备扩展筛选和 proc-address 等特例。 |
| `g_ops.h` | 命令 ID、handle 类型表、命令名表及 Guest/Host 握手使用的命令列表 hash；生成版本声明 164 条 command。 |
| `g_codec.h` | 大型生成文件，负责 Vulkan 结构体字段、数组、嵌套结构的编码和解码；不是独立原创 Vulkan 实现。 |
| `g_guest.h` | 生成的 Guest ICD 入口：将 Vulkan 调用变成 opcode/payload，异步命令先排队，需返回值的调用 flush 后等待 Host answer。 |
| `g_host.h` | 生成的 Host 命令处理器：解码参数、检查 handle、调用手机真实 Vulkan loader 的函数指针、编码返回值。 |
| `g_chain.h` | pNext/扩展结构的手工适配和过滤支持。不能假设 Vulkan 所有扩展结构都能跨桥传递。 |
| `guest.c` | Guest Vulkan HAL/ICD：对象 ID 映射、Guest API level / Vulkan version / extension gating、内存映射、gralloc/AHardwareBuffer 镜像、present/sync_fd、pNext 特例。 |
| `host.c` | Host JNI/服务端：监听 Unix socket、每连接一个服务线程、Host Vulkan 初始化、对象 ID 到真实 VkHandle 映射、命令校验、内存导入、图像 copy-in/copy-out 和 Android AHardwareBuffer 支持。 |

**上游来源判断**

- Vulkan API registry 和结构体语义来自 Khronos Group 的 Vulkan-Headers / Vulkan-Docs 注册表；生成器注释锁定 `vk.xml 1.4.369`。
- `g_codec.h/g_guest.h/g_host.h/g_ops.h` 是 Plus 的生成产物，属于 Khronos API 元数据驱动的本地生成代码；不能把它们说成 Khronos 官方实现。
- `guest.c`、`host.c`、`wire.h`、`gen.py` 是该项目自有桥接实现的主要部分。精确生成输入文件本身没有包含在 `native/vkbridge/`，构建脚本通过 `KHR_INC` 默认读取系统 `/usr/include` 下的 Vulkan headers，因此需要额外锁定并校验输入 `vk.xml` 的实际来源与 SHA 才能完全复现。

**调用流程**

1. Guest Android loader 在 Guest rootfs 的 `vendor/lib[64]/hw/vulkan.default.so` 加载此 ICD。
2. Guest ICD 把 VkHandle 转成每连接的数字 ID，编码命令并通过 Unix domain stream socket 发送。
3. Host 侧 `vkhost_start` 创建 AF_UNIX listener；acceptor 为每个连接创建 detached `serve` worker。
4. Host 用 ID 表查找真实 VkInstance/VkDevice/VkBuffer/VkImage/VkCommandBuffer 等对象，再调用手机自身 `libvulkan.so`。
5. 返回值和输出结构编码回 Guest；命令录制类调用可先排队，减少每条 Vulkan API 的 round trip。
6. swapchain / AHardwareBuffer 路径有额外像素传输和同步处理，不能等同于宿主 GPU 直接扫描 Guest buffer。

**重要实现限制**

- Guest ICD 对外暴露的 API level / Vulkan version / extensions 会根据 Android API 和 Host 驱动能力过滤；生成命令列表 164 不代表向应用完整暴露 164 条命令或全部 Vulkan 1.3 功能。
- `gen.py` 注释明确指出：一般 pNext 链不传递，只处理特定 sampler/image-view 的 YCbCr conversion；`VkAllocationCallbacks` 不传递，Host 使用 NULL。
- Guest 自行模拟部分 API：pipeline cache data 返回空、sparse resources 不支持、`vkQueueBindSparse` 返回 `VK_ERROR_FEATURE_NOT_PRESENT`。
- 稀疏资源、部分外部内存/格式、部分扩展和 render-pass/dynamic-rendering 路径有明确限制；不能只看生成代码的 command 数量判断兼容度。
- Guest/Host handle 表按 ID 与 kind 查找；当前读取到的 `vkh_lookup` 明确检查 ID 是否存在和 handle kind 是否匹配。仍需单独验证 parent-device 关联、生命周期、跨设备误用和销毁后 stale ID 的全部路径。
- 解码器对标量、字节块、数组数量和 arena 分配有边界检查；Host 对消息长度限制为 256 MiB，并拒绝未知 opcode / 未握手消息。仍需把 malformed payload、尾随数据、异常 FD 数量、短读、断连时资源回收纳入 fuzz 结果，而不是只凭代码宣称协议安全。
- `SO_PEERCRED` 当前用于记录连接 PID/UID；这本身不是授权策略。Unix socket 的目录权限、SELinux domain、服务启动顺序和谁能连接还要结合 Android 安装配置审计。
- 共享内存的实现有两条路线：Host 可用 `VK_EXT_external_memory_host` 时导入 Guest memfd 页面；不可用时可尝试 Host 创建 BLOB AHardwareBuffer，再把 FD 返回 Guest。失败时回退 shadow-copy，逐 4 KiB 比较差异并经 socket 传输。不能简单写成“零拷贝 Vulkan”。
- Host 端 `alloc_shared_core` 会检查 device/physical-device、host pointer alignment、FD size、importable memory type、Vulkan allocation/map 成功与否；AHardwareBuffer 路径还检查 dma-buf 与 Vulkan mapping 内容一致。真实手机 driver、SELinux 和 seccomp 条件必须实测。

**测试证据和现实状态（来自同一提交的 STATUS.md）**

- `run-desktop.sh` 在 Mesa lavapipe 上运行端到端测试，包含 compute、buffer/image transfer、offscreen triangle、swapchain/present、fences、线程、客户端异常退出和 hostile wire test；支持 ASan/UBSan，另有 32-bit guest 对 64-bit host 的 `--m32` 路径。
- STATUS 记录过多轮真实设备日志和修复，包括 Android loader 缺失 Vulkan 1.1 查询入口、缺少 Vulkan 1.0 device procs、command pool reset 后 handle 丢失、AHardwareBuffer copy-back、纹理刷新竞态、SurfaceFlinger 多缓冲内容错乱、32-bit `VkExternalFormatANDROID` 字段偏移等。
- STATUS 最后一条 2026-12-12 记录：32-bit Chrome / Android 12L 的黑窗口问题，原因是 32-bit 下 `VkExternalFormatANDROID.externalFormat` 偏移与 64-bit 不同，代码已改为通过结构体读取，增加了回归用例；该修复明确标注“未在手机上运行”。
- STATUS 同时记录：Adreno 829 没有提供 `VK_EXT_external_memory_host`，Guest memfd import 失败，需转向 Host AHardwareBuffer BLOB fallback；该真实 AHardwareBuffer import 路径仍有未覆盖测试点。
- STATUS 中多处图形修复有 desktop test 通过，但明确未在真实手机复验。因此必须区分“桌面回归通过”“某个历史设备日志曾验证”和“当前最新提交已在目标设备验证”。

**性能与图像路径结论**

- Vulkan command stream 能减少 Guest 侧 GPU 驱动依赖，但同步 API 调用仍需要 round trip。
- shadow-copy 方案每次 submit 前比较映射内存，可能扫描很大的 arena；shared memfd/AHB 成功时减少复制，但依赖手机驱动外部内存能力。
- AHardwareBuffer image mirror / present copy-back 仍可能把数 MB 图像通过 Unix socket 回传。STATUS 给出的例子是 768x1280 一帧约 3.9 MB；因此高帧率/高分辨率可能受 socket 带宽、同步等待和 CPU 拷贝制约。
- 这是 Vulkan 用户态 API bridge，不是虚拟 GPU 内核设备，也不创建 Guest Kernel、Stage-2 页表或 VM 隔离边界。

### 7.2 Gralloc：多代 ABI 适配和共享内存句柄，不是一个通用实现

本阶段已阅读：

- `native/grallocwrap/note.h`
- `native/grallocwrap/gralloc_wrap.c`
- `native/gralloc1/gralloc1_aemu.c`
- `native/gralloc5/allocator.c`
- `native/gralloc5/mapper.c`
- `native/gralloc5/build.sh`

**`grallocwrap/note.h` 与 `gralloc_wrap.c`**

- `note.h` 定义 Plus 自己的 RGB note / metadata note，放在底层 gralloc buffer 映射区域末尾，供 HWC、camera、GL/Vulkan bridge 交换 stride、format、尺寸、dataspace、usage、buffer ID 和写入计数。
- 其注释记录了对 AOSP default gralloc 和 Samsung Exynos handle 两种布局的特殊处理；通过检查 native_handle 的 version、fd 数、ints 数、magic、tag、PID 和地址映射，避免把 Mali/Amlogic 等不兼容 handle 当成自己的格式。
- `note.h` 还说明跨进程复制的 handle 可能带着另一个进程中的旧虚拟地址；代码通过 raw `msync` 系统调用探测地址是否仍映射，避免直接解引用陈旧地址。注意注释中函数名 `note_mincore` 与实际发出的 syscall（msync）不一致，属于命名/注释误导，审计时应以汇编 syscall 号和调用参数为准。
- `gralloc_wrap.c` 包装原始 AOSP gralloc，并在锁定/解锁时维护共享 metadata 写计数；它依赖特定 handle 布局，不能假设能包住任意 OEM gralloc。
- STATUS 记录 2026-12-06 对写计数竞态的修复：write lock 时增加计数并置 `NOTE_LOCKED`，unlock 时清位并再次增加计数；有 desktop 单元测试覆盖 lock/unlock、只读 lock、失败 lock、外来 handle、空 handle、驱动内部 bump 和多线程。

**Gralloc1**

`native/gralloc1/gralloc1_aemu.c` 是面向 32-bit MT8696 Guest 的自包含 Gralloc1 模块，注释说明其目的是修复 allocator service 只尝试特定 module/device 名称导致无法打开 gralloc 的问题。

- 以 memfd 为 backing store，handle 带单个 fd 和 buffer ID；进程内引用计数、映射和锁状态放在按 handle 指针索引的表中。
- 实现 descriptor、format/stride/size 计算、allocate/import/retain/release、lock/unlock、transport size 等 Gralloc1 API。
- 限制最大维度与单 buffer 大小（源码常量 256 MiB），支持一组明确列出的 RGB/YUV/RAW formats；其他格式返回 unsupported。
- 对 IMG 私有 ioctl 提供少量兼容 stub；未知 function ID 返回 `GRALLOC1_ERROR_UNSUPPORTED`，因为调用端不检查 NULL 函数指针。
- 这是项目针对目标固件 ABI 的适配实现，不是 AOSP 完整 gralloc1 的逐行 fork。

**Gralloc5**

- `allocator.c` 手写 Android 17 AIDL IAllocator v2 的 Binder NDK parcel 序列化/反序列化，并注册 `android.hardware.graphics.allocator-service.aemu`。
- `mapper.c` 实现 stable-C IMapper 5 ABI，继续使用 engine default gralloc 分配、映射和 lock buffer，通过 `note.h` 中的 metadata 回答 format/plane/dataspace 等查询。
- README/源码说明其不包含 AOSP generated AIDL code / AOSP headers；Parcel layout 按 NDK backend 手工布局。需要与 Android 17 对应 AOSP stable-C interface 和 libbinder_ndk 实际实现逐字段比对，不能只凭“接口版本 5”认定 ABI 兼容。
- mapper 的 metadata 支持是有限子集：例如没有 DRM fourcc/modifier、metadata list 返回空、部分 setter unsupported、view support unsupported；dump 相关接口也不是完整诊断实现。
- `m_lock` 等路径对 acquire fence 进行 poll 并关闭；需测试 poll 超时/错误是否应向上返回，不能默认等待成功。
- 构建脚本显示 allocator service 链接时创建空的 `libbinder_ndk.so` stand-in，仅用于构建阶段提供符号/DT_NEEDED；运行时依赖 Guest 自身真实库。这不是把空 stub 一并打包运行，但必须在产物检查中确认没有误把 stand-in 输出混入 assets。

### 7.3 Camera AIDL HAL：自有 Binder 服务，复用 Camera3 host core

本阶段已阅读：

- `native/camerahal-aidl/README.md`
- `native/camerahal-aidl/camera_aidl_service.c`
- `native/camerahal-aidl/host_core_a.h`
- `native/camerahal-aidl/host_core_b.h`
- `native/camerahal-aidl/sync-core.sh`
- `native/camerahal-aidl/build-service-zig.sh`
- `native/camerahal-aidl/tests/run.sh)

确认如下：

- Android 13+ 的 `android.hardware.camera.provider-service.aemu`，使用 `libbinder_ndk`，手工解析/写入 AIDL Parcel，不依赖 HIDL camera provider/device 实现或 hwservicemanager。
- 支持的 frozen AIDL camera provider/device 版本 1..4；当前默认编译宏 `CAM_AIDL_VERSION=1`，通过 build script 参数指定接口版本。
- Provider、Device、Session 三个 Binder 类分别处理 transaction code；服务注册为 `android.hardware.camera.provider.ICameraProvider/internal/0`。
- Host 相机数据/控制/帧处理复用 `camerahal-n64/camera_hal3_host.c` 的内容；`sync-core.sh` 从原文件生成 `host_core_a.h` / `host_core_b.h`，因此这两个头文件是生成副本，不是独立原创上游。
- 应用 buffer 经 AIDL NativeHandle 导入为 AHardwareBuffer，再用 `AHardwareBuffer_lockPlanes` 读取真实 plane 地址/stride；不要求通过 legacy gralloc module 锁定。
- FMQ descriptor 返回空，metadata inline 传输；支持 IMPLEMENTATION_DEFINED、YCbCr_420_888、BLOB 的受限组合。
- 明确不支持 RAW、input/offline session、HAL buffer management、physical camera、torch service、hotplug 等能力。
- 测试脚本用 host-side fake Binder/AHardwareBuffer/CAM2 bridge，并在 ASan/UBSan 下验证 parcel framing、带 padding 的 plane stride、像素/JPEG trailer；README 明确声明“尚未在 guest 中运行”。
- 上游接口来源是 AOSP `hardware/interfaces` 的冻结 AIDL camera provider/device 定义；具体本地镜像分支在 README 中标为 LineageOS lineage-24.0。精确生成文件/接口 revision 仍需保存 commit SHA 和 aidl hash 才可复现。

### 7.4 GL compatibility helpers：每个小库只修复具体历史 ABI / driver 问题

本阶段已阅读：

| 文件 | 已确认实现 |
|---|---|
| `native/glbuf/glbuf.c` | preload 到 Android 4.4 GPU bridge server；包装 accept/read/poll，将每次 socket read 改成按 256 KiB chunk 预读，以降低每个 GL 命令多次 syscall 的开销。 |
| `native/glid/glid.c` | preload hook `glGetString`，仅可通过环境变量改写 GL_VENDOR / GL_RENDERER；其他字符串交给真实驱动。它会造成 guest 看到的 GPU 名称与实际执行 GPU 不一致，不能作为可信硬件能力证明。 |
| `native/glroute/route.c` | 对 32-bit native ARM64 engine 程序按线程选择真实 GL bridge 或 SwiftShader，线程首次调用时固定 backend；主要解决游戏 GL 与轻量 UI/Chromium RenderThread 对 renderer 的不同需求。 |
| `native/glsplit/split.c` | EGL/GLES 多库名转发到单一桥接实例；修正 GL_UNPACK_ALIGNMENT / ROW_LENGTH 导致的纹理越界，并处理部分 client-side vertex array split。 |
| `native/gles1fix/gles1fix.c` | 对 SwiftShader 4.1 fixed-function GLES1 颜色值恰好 1.0 时错误变黑的问题，将部分 current color/client arrays 值压到 0.9995；注释明确某些 buffer-backed color array 和 lighting 路径未覆盖。 |
| `native/glbuf/glbuf.c` | 仅优化旧服务读取路径，不是图形 API 实现或新渲染后端。 |
| `native/eglprobe/eglprobe.c` | 诊断 Guest EGL configs、ES2/ES3 context 创建、eglGetError 和 GL strings；用于定位 SurfaceFlinger 因 EGLContext 创建失败而退出的问题。 |

这些模块分别依赖 Android EGL/GLES、SwiftShader 或项目已有 GL bridge。不能把它们统一归类成 ANGLE；在当前 ZeroDroid 产品路线中，GL/Vulkan host GPU bridge 可作为图形后端研究，但必须与 Guest VM 的内存、同步、buffer import/export 接口重新设计。

### 7.5 本阶段形成的 ZeroDroid 参考边界

可研究并重新设计的概念：

- 版本化、ABI 中立的 host/guest 图形命令协议；
- handle ID 与类型检查、FD 传递、共享内存协商和显式 fallback；
- gralloc buffer metadata、跨进程 handle 生命周期和 fence 语义；
- Guest Vulkan ICD 到 Host Vulkan 的 capability negotiation；
- Camera2 host passthrough、AIDL service 和 buffer plane mapping；
- Android 不同代际 gralloc/HAL ABI 适配策略；
- desktop lavapipe + ASan/UBSan + hostile protocol test 的测试架构。

不应照搬到 ZeroDroid 生产运行时：

- QEMU linux-user engine；
- 用 seccomp + userspace syscall emulation 伪装独立 Guest Kernel；
- 仅靠 Binder daemon、SELinux userspace daemon 或伪造设备节点声称具备内核隔离；
- 仅改写 GL_VENDOR / GL_RENDERER 就宣称真实 GPU identity 或 capability；
- 将 Guest 普通 memfd/gralloc 线性 buffer 直接假设为手机 GPU 可用的 optimal-tiling Vulkan image；
- 在未完成真实设备验证前宣称零拷贝、完整 Vulkan 1.3、完整 AIDL Camera 或 OEM 通用兼容。

## 8. 后续剩余任务（更新）

- [ ] 348 个生产候选文件仍需逐文件完成，不以本阶段模块级总结代替。
- [ ] `vkbridge` 的 164-command 生成表需要与实际 `COMMANDS`、Host/Guest proc exposure、STATUS 中历次手工补丁逐项核对；特别要核对 `gen.py` 与生成头文件是否可从当前输入精确再生。
- [ ] 对 Vulkan Host 的 parent-device / parent-instance handle 关系、跨设备资源误用、handle 销毁和多连接隔离增加负面测试。
- [ ] 对 Vulkan protocol 做独立 fuzz：异常 FD、SCM_RIGHTS 多 FD、MSG_CTRUNC、长度截断、数组计数、pNext 非法结构、连接半关闭、重复/乱序命令、巨大分配和资源耗尽。
- [ ] 在至少一台真实 Android 设备完成当前固定提交的 Vulkan 1.0/1.1 loader、SurfaceFlinger present、AHardwareBuffer、sync_fd、32-bit guest 全链路回归；当前 STATUS 中最新修复仍有未实机验证项。
- [ ] 锁定 Vulkan-Headers 的精确 Git commit 和 `vk.xml` SHA-256，而不是只写 1.4.369 版本字符串。
- [ ] 对 `gralloc5` stable-C mapper ABI、allocator AIDL parcel layout 与 AOSP/Android 17 官方定义逐字段比对。
- [ ] 对 `grallocwrap/note.h` 自定义 handle metadata 做跨进程、进程退出、FD 重用、地址重映射、buffer size 极值和并发 lock/unlock 测试。
- [ ] 对 Camera AIDL service 的 provider/device/session 每个 transaction code、parcel field order、interface version/hash、错误语义与 AOSP frozen AIDL 版本做逐方法比对；当前测试不等于 guest 实机验证。
- [ ] 继续审计 Camera HAL 3 host passthrough、GNSS、Radio、Power、Keymaster、NPU、Light、Sound Trigger、HWC、Vulkan/GL tests 和其余未完成 native 目录。
- [ ] 对 296 个 vendored 文件追溯上游项目、版本、许可证、patch 和是否真正参与生产链接。



---

## 9. 第三阶段：固件解包 / 压缩解码核心（native/archive）

本阶段逐项阅读了：

- `native/archive/README.md`
- `native/archive/build.sh`
- `native/archive/sources.sh`
- `native/archive/include/aemuarc.h`
- `native/archive/src/arc_internal.h`
- `native/archive/src/arc_codec.c`
- `native/archive/src/arc_7z.c`
- `native/archive/src/arc_rar.c`
- `native/archive/src/arc_jni.c`
- `native/archive/src/c_lz4l.c`
- `native/archive/src/c_lzma.c`
- `native/archive/src/c_zlib.c`
- `native/archive/tests/run.sh`
- `native/archive/tests/run_rar_tests.py`

### 9.1 这是一个项目自有的多格式 C 解码 API + 多个上游解码库

`libaemuarc.so` 取代 importer 中分散的 Java 解码库，向 Java 暴露统一 JNI API。它不是从单一上游 fork 出来的整体压缩库，而是：

- 项目自有的统一 API / stream decoder contract / 7z reader / RAR reader / JNI glue；
- 复用多个第三方上游解码实现；
- 对不同固件镜像/ramdisk 常见格式增加流式、拼接成员、padding 和兼容性处理。

README 声明的 vendored 版本：

| 第三方目录 | 上游库 | 声明版本 | 在构建中的用途 |
|---|---|---:|---|
| `third_party/zlib` | zlib | 1.3.1 | gzip / zlib / raw deflate |
| `third_party/bzip2` | bzip2 | 1.0.8 | bzip2 |
| `third_party/lz4` | LZ4 | 1.10.0 | LZ4 frame / block |
| `third_party/zstd` | Zstandard | 1.5.7 | Zstd decode |
| `third_party/brotli` | Brotli | 1.1.0 | Brotli decode |
| `third_party/lzma-sdk` | 7-Zip LZMA SDK | 25.01 | XZ / LZMA / 7z coder、PPMd、BCJ/BCJ2 等 |

README 称这些 vendor 源码为 unmodified upstream sources，并标明每个目录有许可证文件；但这仍需对每个 vendor 目录的源码与官方 tag/commit 做 hash/diff 核对，才能形成“未修改”的独立证据。当前只能把它记录为项目声明的版本与来源。

### 9.2 项目自有核心实现

| 文件 | 实现与边界 |
|---|---|
| `aemuarc.h` | 定义 codec enum、统一 status enum、push decoder API、7z/RAR seekable source API；把压缩输入流和容器文件读取接口统一成稳定 C ABI。 |
| `arc_codec.c` | codec factory 与统一 step contract；每种压缩格式由 `arc_ops` backend 实现。 |
| `arc_internal.h` | 内部 backend vtable，定义 create/step/destroy；把不同第三方 decoder 包装为统一流式模型。 |
| `c_lz4l.c` | 自有 LZ4 legacy `lz4 -l` decoder，面向旧 Linux initramfs/Android ramdisk；支持独立块、拼接流、skippable frames 和末尾零 padding，单块解码上限 8 MiB，截断输入返回明确错误。 |
| `arc_7z.c` | 使用 7-Zip SDK 解析容器元数据，但自有 folder planner / stream decoder 将可支持的 7z folder 以流方式解码；支持 Copy/LZMA/LZMA2/PPMd/BZip2/Deflate、BCJ/ARM/ARM64/ARMT/PPC/SPARC/IA64/RISC-V/Delta 及 BCJ2。不可流式处理的 folder 受 `mem_cap` 限制，超过上限返回 unsupported，交给 Java fallback。 |
| `arc_rar.c` | 项目自有 RAR 3/4/5/7 parser/decoder，文件头明确声明按公开格式说明编写，不使用 unrar 源码。包含 Huffman、LZ、PPMd、RAR filters、RAR3 标准 VM filter recognition、solid chain 解码和 CRC32 校验。 |
| `arc_jni.c` | 注册 JNI natives，暴露 push decoder、7z/RAR FileChannel read-at 等接口；把 native 错误转换为 IOException / UnsupportedOperationException / OutOfMemoryError。 |

**RAR 的支持范围不是“所有 RAR 都支持”：**

- 支持 RAR 3.x/4.x unpack versions 29/36、RAR 5.x/7.x、stored entries、SFX stubs、solid archive。
- 不支持 RAR 1.x/2.x 压缩、加密数据/加密头、多卷、未知大小条目、非标准自定义 RAR3 VM 程序。
- BLAKE2sp hash 不验证，主要校验 CRC32。
- README 明确指出 E8/Itanium/RGB/Audio 等部分 filter 没有 fixture；实现错误时依赖 CRC 检测并让 Java junrar fallback 接管。

### 9.3 测试质量与尚未覆盖的风险

- `tests/run.sh` 构建 plain 与 AddressSanitizer 两种版本。
- `run_tests.py` 与 xz/gzip/bzip2/python lz4/zstandard/brotli/7-Zip 参考工具比较；测试小到 1 byte 的输入/输出 chunk、拼接流、padding、truncation、corruption、7z solid/non-solid、BCJ2、Unicode 名称、正序/逆序/跳读和损坏归档。
- `run_rar_tests.py` 对 42 个 RAR fixtures 采用整块、1-byte、逆序、跳过奇数条目四种读取模式；另有固定 seed 的 300 轮损坏输入 fuzz，ASan/UBSan 环境下检查 crash/hang。
- 这比仅有 happy-path 单元测试可靠，但还不是长期 coverage-guided fuzzing；也不能替代对恶意超大 header、整数边界、压缩比炸弹、嵌套容器、CPU 消耗、文件名路径穿越、重复条目和解包目标目录的上层安全检查。
- `arc_jni.c` 的 `n_dec_step` 直接以 Java 传入的 `in_off/in_len/out_off/out_cap` 做 native pointer arithmetic 和访问；该 native 入口片段没有先对照 `GetArrayLength` 验证范围。应继续核对 Java wrapper 是否在每条调用路径上严格验证这些参数，并对 native 层补防御性检查，避免仅依赖 Java 调用约束。
- `arc7z_open` / `arcrar_open` 接收 `mem_cap`，对不能流式解码的 folder、RAR dictionary/window 进行资源限制；但最终允许的 cap、来自 Java 哪个配置、是否能被输入文件控制，需要继续沿调用链核对。
- archive build 通过 `sources.sh` 显式选择 vendor 源文件，并为 Android 用 zig/musl headers + 临时 stand-in libc 链接，运行时由 bionic 提供真实 libc imports。需要对最终 so 的 DT_NEEDED / undefined symbol 与构建日志核验，确保 stand-in libc 不被错误打包。

### 9.4 ZeroDroid 的可借鉴性

可借鉴：统一 C ABI、push decoder contract、seekable source callback、流式 7z solid 解码、显式 memory cap、格式能力声明、参考工具 differential testing、损坏输入 ASan fuzz。

不可直接照搬：其 RAR/7z 解码器和 Android JNI glue 与 ZeroDroid 的 Guest VM、hypervisor、kernel 或 HAL 没有关系；只属于 ROM/GSI/firmware importer 的工具链。引入 vendor 源码时必须保留其原许可证、版本与 NOTICE，并单独处理 GPL/AGPL 项目整体许可证兼容性。

## 10. 剩余研究优先级（再次更新）

1. `native/aemu_selinux/third_party/libsepol`：目前发现体量大、包含 `services.c.orig` 和本地 patch，需要锁定上游 libsepol 版本、检查 diff、许可证和修改是否影响 policydb / AVC 语义。
2. `native/tund`：网络栈 / TUN 用户态引擎，需判断其是否真正转发、封装哪些协议，依赖的 TCP/IP 实现和性能边界。
3. `native/gnsshal`、`radiohal`、`powerhal`、`keymaserhost`、`npuhal`、`lightshal`、`soundtrigger3-stub`：按 Android AIDL/HIDL 版本和 AOSP 接口逐项核验。
4. `native/camerahal-legacy`、`camerahal-n64`、`composer32`、`hwcomposer`、`hwchal`、`halhost`：与 AOSP HAL ABI、真实 Guest linker/loader 和 buffer/fence 生命周期逐项比对。
5. `native/apwrap`、`hostjni`、`hidlcompat`、`tscompat`、`xattrshim`、`guestshim` 剩余头文件：建立调用者、动态链接符号、运行时加载位置和 build target 的逐文件映射。
6. 对所有已审计模块继续完成上游 exact commit / license / diff 对照；当前报告的模块级源代码阅读不等于完整供应链审计。


---

## 11. 第四阶段：SELinux policy engine / libsepol 与用户态 TUN 网络栈

### 11.1 aemu_selinux：有真实 policydb 决策逻辑，但 enforcement 只覆盖引擎转发的操作

本阶段已阅读：

- `native/aemu_selinux/README.md`
- `native/aemu_selinux/INTEGRATION.md`
- `native/aemu_selinux/include/aemusel.h`
- `native/aemu_selinux/src/aemusel.c`
- `native/aemu_selinux/src/aemusel_cil.c`
- `native/aemu_selinux/src/aemusel_fs.c`
- `native/aemu_selinux/src/aemusel_label.c`
- `native/aemu_selinux/src/aemusel_task.c`
- `native/aemu_selinux/src/aemusel_server.c`
- `native/aemu_selinux/src/aemusel_client.c`
- `native/aemu_selinux/src/aemusel_wire.h`
- `native/aemu_selinux/src/aemusel_sockclass.c`
- `native/aemu_selinux/src/aemuseld.c`
- `native/aemu_selinux/third_party/libsepol/VERSION`
- `native/aemu_selinux/third_party/libsepol/PATCHES.md`
- `native/aemu_selinux/third_party/libsepol/src/services.c`
- `native/aemu_selinux/third_party/libsepol/src/services.c.orig`
- `native/aemu_selinux/third_party/libsepol/src/polcaps.c`
- `native/aemu_selinux/build.sh`
- `native/aemu_selinux/build-android.sh`
- `native/aemu_selinux/build-zig.sh`
- `native/aemu_selinux/sync-to-qemu.sh`

**实现定位**

- `aemusel.c`：加载 binary policy、context↔SID 转换、AVC/AV decision、权限字符串到 mask、policy transition / member / change SID、ioctl xperm 和 socket label。
- `aemusel_fs.c`：模拟 selinuxfs 的文件/目录、状态页、policy load、enforce、class/permission/booleans/AVC 等接口和事务式 write。
- `aemusel_task.c`：模拟 proc attr 的 current/exec/fscreate/keycreate/sockcreate/prev、fork 状态继承和 exec domain transition。
- `aemusel_label.c`：将 security.selinux 和其他 xattr 保存在用户态 label store，按 inode 信息持久化；无已存 label 时按 file_contexts / genfscon / fs_use 解析。
- `aemusel_server.c` / `aemusel_client.c`：一份 daemon 服务一个 boot 的 Guest 进程；客户端通过 Unix socket RPC 调用 API，状态页通过共享映射和 FD 传递。
- `aemusel_cil.c`：在 GSI 没有 precompiled binary policy 时，使用 libsepol CIL compiler 编译 split CIL policy；源码注释标注 2026-12-11 新增。

**libsepol 上游与本地修改**

- `third_party/libsepol/VERSION` 当前内容是 `3.9`。
- `PATCHES.md` 记录：从 3.5 升级到 3.9，以支持 Android 17 policy 中的 netlink_xperm（policy v34+）和 functionfs_seclabel；本地 patch 包含 `services.c/services.h` 的 filename_trans name-based transition，以及 `polcaps.h/polcaps.c` 的 functionfs_seclabel capability bit。
- `cil/` 加入同一 release 的 CIL compiler；`cil_lexer.c` 声称由 `cil_lexer.l` 经 flex 生成。
- `services.c.orig` 与 `services.c` 的首个差异出现在 `sepol_compute_sid` 的函数签名附近：当前文件增加 `objname` 参数，对应 filename_trans patch。此文件很像用于保留打补丁前原始文件的备份，但还需核对是否来自 libsepol 3.9，而非旧 3.5。
- README 标注 LGPL-2.1-or-later；`LICENSE` 文件在 vendor 目录。应把 3.9 上游 tag/commit、两个 patch 的完整 diff、`services.c.orig` 来源和编译文件清单纳入供应链记录。

**重要安全边界**

1. 这套系统确实使用 libsepol 的 policydb / security-server 计算逻辑，不是纯粹的“全部 allow”假实现；但它仍是用户态 policy decision engine，不是内核 LSM。
2. `aemusel.c::se_check` 明确在 `s->pdb == NULL` 时直接返回 allow。也就是说，在 enforcing 配置下，如果 policy 没有成功加载，当前核心决策函数仍是 allow-all。必须检查启动顺序是否保证 policy load 成功后才允许启动 Guest；建议 enforcing 模式下 policy 未加载时 fail closed，或至少拒绝 Guest boot。
3. `force_permissive` 会把所有决策视为 permissive，并让 deny 变成 allow；这符合 permissive 模式，但不能将这种状态误报成真正 enforcing。UI、日志和 Guest 的 ro.boot.selinux 值应明确区分。
4. README 自己列出尚未完成：file creation labels 覆盖不完整、kernel per-syscall checks 未完成、Android 8–9 split CIL policy 未支持（当前 CIL compiler 的新增功能需核对目标 policy 版本）。
5. 只有引擎把 open/read/write/mmap/stat/readdir、xattr、exec、fork/clone、socket/SO_PEERSEC 等操作完整转给 daemon，policy 才能生效。任何没被 hook 的直接 syscall、ioctl、设备驱动路径、内核对象创建都绕过这个用户态 decision engine。
6. README 说明 32-bit 程序在 native engine 下仍跑 QEMU 且没有接入该 daemon，libselinux 继续报告 disabled；这是一个明确的 SELinux coverage gap。
7. `aemusel_label.c` 的 `hslot(ino, dev)` 忽略 dev，`lbl_find` / `lbl_drop` 实际只比较 inode number，不比较 device number；虽然持久化记录存了 dev，运行时查找仍可能把不同文件系统上 inode number 相同的文件混为一个 label。注释假设“one image root = one fs”，但 Android system/vendor/product 等镜像可能有多个 mount/filesystem；应修正 key equality 或证明所有参与 label store 的路径处于单一 inode namespace。
8. `aemusel_server` 将 RPC socket chmod 0600，权限边界依赖目录和 UID；当前已看到每连接一个线程和父进程 ancestry adoption，但仍需检查 RPC 操作的 peer credentials、FD passing 和 PID reuse 情况。
9. 许可证标注需要统一：README 说“code here GPL-3.0-or-later”，但 `include/aemusel.h`、`src/aemusel_client.c` 顶部 SPDX 为 GPL-2.0-or-later；`sync-to-qemu.sh` 明确把 client 复制到 QEMU fork。应逐文件维护 license matrix，不能只用 README 的总声明代替 SPDX。

**ZeroDroid 判断**

可以研究 policydb 读取、AVC、CIL compile、Guest SELinux ABI 兼容和 daemon/RPC 接口。但 ZeroDroid 如果启动真正的 Guest Kernel，应优先让 Guest Kernel 自己启用 SELinux LSM，并使用 Guest policy / init / selinuxfs；用户态模拟只能作为无 Guest Kernel 兼容运行路径，不能代替真正 Guest Kernel 的强制访问控制。

### 11.2 tund：TUN descriptor 模拟 + 用户态 TCP/UDP/IP engine

本阶段已阅读：

- `native/tund/engine.h`
- `native/tund/engines.c`
- `native/tund/tunproto.h`
- `native/tund/tund.c`
- `native/tund/stack.c`
- `native/tund/build.sh`
- `native/tund/build-zig.sh`

**运行机制**

1. Guest 进程打开 `/dev/net/tun` / `/dev/tun` 时，runner 不打开手机内核的 TUN driver，而是给 Guest 一个连接到 Host `tund` 的 Unix `SOCK_SEQPACKET` socket。
2. `tunproto.h` 定义版本化的 `TUNSETIFF` 控制包、接口配置消息（IPv4/IPv6/MTU）以及 AEHU UDP 头。
3. `tund.c` 负责设备 attach/detach、接口名、MTU、UID/PID、epoll、统计、capture flag 和 packet validation；默认 engine 是 `null`。
4. `engine.h` 抽象 `inject/watch/rewatch/unwatch/active` 等 Host callback，允许选择 null/log/reflect/stack。
5. `stack.c` 是项目自有的精简用户态网络栈：Guest TCP socket 经 loopback “door”传来目标地址，Host 侧生成 TCP SYN/data/ACK/FIN IP packet 注入 VPN；Guest UDP datagram 经 AEHU header 传入，DNS query 也被封装成 UDP/IP packet 送入 tunnel，回包再写回 guest socket。
6. 该设计不直接使用手机的外部网络接口；Guest VPN app 与 Guest app 的流量在这个用户态网络层内部经过 VPN tunnel，支持 VPN-on-VPN。

**明确限制（来自 stack.c 文件头和实际代码）**

- 没有 TCP window scaling、SACK、完整拥塞控制；使用固定 in-flight 上限和 go-back-N 风格重传。
- out-of-order segment 丢弃并要求重传。
- UDP datagram 超过 tunnel MTU 就丢弃，不做 IP fragmentation/reassembly。
- ICMP 不转发。
- UDP flow 从 Guest 第一个 datagram 发起，不接受 unsolicited incoming UDP flow。
- 只接受目标地址与 TUN interface 地址匹配的 IPv4/IPv6 TCP/UDP packet；其他协议不处理。
- `tund.c::ip_ok` 只核对 IPv4/IPv6 header length 与 packet length，不等于完整 IP checksum/extension-header/fragment validation。
- 默认 `null` engine 只 drop/count；只有显式 `-e stack` 才实际模拟网络流量。

**安全边界**

- `tund` 的 Unix socket 当前 chmod 0666；真实可访问范围还取决于 socket 父目录权限和 App sandbox。应核实 socket path 所在目录、是否可能被同 UID 以外进程访问，以及是否需要 SO_PEERCRED / SELinux peer policy。
- `tunproto.h` 明确字段结构和协议版本，但还需检查请求 PID/UID 是否由 runner 可信注入，是否允许 Guest 任意伪造另一个 Guest UID/PID；服务端是否校验这些身份字段。
- socket packet framing、MTU 边界、IPv4 options、IPv6 extension headers、TCP sequence wrap、RST/FIN 竞态、UDP flow exhaustion 和 DNS spoof/replay 应纳入 fuzz / integration tests。
- 这不是内核 TUN 设备，不是独立 Guest Kernel 网络栈；它是给无 Guest Kernel 的 native engine 补出的用户态 TCP/UDP/IP 仿真层。

**ZeroDroid 判断**

可借鉴 TUN API compatibility 和 VPN integration 测试；若 ZeroDroid 运行真实 Guest Kernel，应优先提供真正的 virtio-net / tap-like virtual NIC、vhost/user backend 或经验证的网络后端，并让 Guest Kernel 自己执行 TCP/IP stack。不要把 `tund/stack.c` 当成 VM 网络硬件或完整 Linux 网络栈。

## 12. 后续待完成的关键核验

- [ ] 从上游 SELinux `libsepol v3.9` 精确 tag/commit 重新取源，比较 vendor tree 全量 diff；核验 `services.c.orig` 是 3.9 未修改原文件，并验证 PATCHES.md 所称“nothing else changed”。
- [ ] 核验 libsepol 3.9 中 functionfs_seclabel policy capability 的 ABI bit 与对应 Guest Kernel 版本一致。
- [ ] enforcing 模式在 policy load 失败、policy 空、policy reload、daemon crash、RPC timeout 时应 fail-closed；增加启动 gate 和负面测试。
- [ ] 修复或验证 `aemusel_label.c` 的 inode/device key 冲突；对多个分区 mount 的相同 inode number 做测试。
- [ ] 审计 `aemusel_server.c` RPC dispatch 的每个 opcode、FD passing、peer credential、PID reuse、task adoption 和并发请求；检查未授权客户端能否 load policy / setenforce。
- [ ] 逐项核验 TUN protocol 中 UID/PID、接口配置消息的可信来源；验证 socket 0666 在真实运行路径中的可达性。
- [ ] 阅读并测试 `tund/stack.c` 的完整 TCP/UDP 状态机、超时、重传、buffer limits、checksum 和 malformed packet handling。
- [ ] 为 `aemu_selinux` 和 `tund` 建立独立的 ASan/UBSan/fuzz target，并在实际 Android Guest 场景完成 VPN / enforcing / fork/exec 测试。


---

## 13. 第五阶段：Telephony / GNSS / Power / NPU / Light / SoundTrigger / HIDL compatibility

### 13.1 Radio HIDL：自定义 hwbinder Parcel 实现的虚拟 modem

已阅读：native/radiohal/radio_service.c、radio_binder.h、radio_emit.h、build-service-zig.sh。

- radio_binder.h 自行定义 Binder transaction、flat_binder_object、binder_buffer_object、HIDL parcel、hwbinder ioctl 结构和辅助函数；没有依赖 libhidl / C++。
- radio_service.c 注册 Android Radio HIDL 1.0–1.4、Radio Config 1.0/1.1 以及 Samsung SecBridge 兼容服务；处理 response/indication callback、death notification、slot 选择、数据连接、SIM/注册状态等。
- radio_emit.h 根据 /vendor/etc/aemu-radio.conf 构造 SIM、ICCID、IMEI、网络注册、信号、通话、数据连接和 SMS 等状态；host 通过 /dev/socket/aemu-radio 发送 ring/SMS/cell broadcast 命令。
- 这是 AEmulator 自己的 modem simulator，不是 Qualcomm/MediaTek modem RIL，也不连接真实基带。协议兼容层通过手写 HIDL parcel 实现，必须与对应 AOSP HIDL .hal 结构和 transaction order 做逐方法对照。
- dual SIM 通过第二个进程/实例和第二份配置、socket 实现；并非真正多 modem hardware。

### 13.2 Radio AIDL v5：接口覆盖广，但很多方法是默认值应答，不代表真实 modem 功能

已阅读：native/radiohal-aidl/README.md、fetch-aidl.sh、aidlmodel.py、gen_aidl_tables.py、radio_aidl_gen.h、radio_aidl_service.c、build-service-zig.sh、tests/host_test.c、tests/verify.py。

来源与生成链：

- fetch-aidl.sh 从 LineageOS android_hardware_interfaces 的 lineage-24.0 分支 sparse clone radio/aidl/aidl_api，拉取冻结 AIDL v5 的七个 package（config/modem/sim/network/data/voice/messaging）。
- aidlmodel.py 是项目自写的最小 AIDL parser，不是 AIDL compiler；只支持当前接口中用到的 package/parcelable/union/enum/interface/nested declarations/const/default 等子集。
- gen_aidl_tables.py 生成 radio_aidl_gen.h，包含 transaction code、method response schema 和默认 parcelable 字段；生成器不是 AOSP 工具。
- radio_aidl_service.c 使用 libbinder_ndk C API 单线程 polling，不依赖 libc++；注册七个 AIDL services，版本 5，兼容 Android 14+ / Android 17。
- README 声称所有 203 request methods 都有 framed response，但未实现功能以默认值或 REQUEST_NOT_SUPPORTED 返回。PIN、logical channel/APDU、NV、handover、CDMA SMS、USSD 等明确 unsupported；IRadioIms / IRadioSap / legacy CDMA / 多 data-call interface 等未覆盖。
- Host 和 Guest 通过相同配置与 socket 命令复用 HIDL modem 的模拟状态。
- 测试用 fake libbinder_ndk 记录交易，并逐项解码 Parcel header、descriptor、response code、serial、参数、parcelable size 和尾随字节；README 明确说明只证明 Parcel framing，不证明真实 Guest 行为，且尚未设备运行。

**重要结论：** “203 methods answered”只说明 transaction surface 被覆盖，不等于 203 项 telephony 功能已实现。默认空值若与 framework 状态机不匹配，仍可能引发系统行为异常；必须对实际 framework 调用序列和响应语义做设备测试。

### 13.3 GNSS：一个核心状态模型 + 三种 Android HAL 前端

已阅读：native/gnsshal/gps_hal.c、gnss_core.h、gnss_hidl_service.c、gnss_aidl_service.c、build-hal-zig.sh、build-services-zig.sh、tests/hal_test.c、tests/hidl_test.c、tests/aidl_test.c。

- gnss_core.h 是三种前端共用的 freestanding GNSS core：连接 host GPS bridge /dev/aemu_gps，接收位置/状态，计算可见卫星、fix、NMEA 等数据；单线程 pump link。
- gps_hal.c 提供 Android 2.3–7.1 legacy hardware/gps.h module，安装为 gps.default.so，并被 Android 8–11 的 HIDL 1.0 wrapper 使用。
- gnss_hidl_service.c 手写 hwbinder，注册 GNSS HIDL 2.1 并提供继承接口 2.0/1.1/1.0；measurement/batching/AGNSS/config 等 extension 以 transaction failed 表示 unsupported。
- gnss_aidl_service.c 通过 libbinder_ndk C API 注册 Android 14+ GNSS AIDL v2 IGnss/default；measurement/batching/geofence/AGNSS/config extension 均 unsupported，避免返回空 binder 让 framework 解引用。
- 构建脚本将 legacy HAL 编译为 arm/arm64/x86/x86_64，并构建 arm64/x86_64 HIDL/AIDL service。
- 测试分别覆盖 core/legacy HAL、HIDL fake hwbinder 和 AIDL fake binder，使用 ASan/UBSan；这仍不是设备上的 GNSS framework 集成验证。
- 来源判断：HIDL ABI 来自 AOSP hardware/interfaces gnss HAL 结构；AIDL interface 来源为 AOSP hardware/interfaces/gnss/aidl frozen v2（源码头注释标 Apache-2.0）；具体接口 hash/commit 尚未在仓库内锁定。

### 13.4 Power HAL：两代接口都只是“无真实 governor 的空后端”

已阅读：native/powerhal/power_hal.c、power_service.c、build.sh、build32.sh、build-service-zig.sh、tests/test_power_service.c。

- HIDL legacy power.default.so 的 init / setInteractive / powerHint / setFeature 都是 no-op；因为 Guest 没有独立 CPU governor、GPU 和 display panel，目的是让旧 power service 能正常加载模块。
- Android 15/16/17 的 AIDL android.hardware.power.IPower/default v6 由 power_service.c 提供；报告 usesSessions=false、无 modes/boosts/session hints、无 CPU/GPU headroom；依赖这些能力的调用返回 EX_UNSUPPORTED_OPERATION。
- 该 AIDL service 没有使用 AOSP generated code/header，而是根据 NDK Parcel layout、V6 transaction code 和反汇编的 SupportInfo layout 手工实现；对 prerelease image 的 interface version/hash 变化有兼容风险。
- build script 使用临时空 stub shared objects 生成 DT_NEEDED/undefined symbol 项，运行时由 Guest 的 bionic/libbinder_ndk 解析；需在最终 ELF 产物核验 stub 本身未打包替代真实库。
- 有 host fake binder 测试，但仍需要在 Android 15/16/17 framework 上验证真实事务序列。

### 13.5 NPU Scheduling：明确是“无 NPU 的兼容 stub”

已阅读 native/npuhal/npu_service.c 与 build-service-zig.sh。

- 注册 android.hardware.npu.IScheduling/default，目的是避免 Android 17 NpuManagerService 因等待服务失败而杀死 system_server。
- Guest 没有 NPU；所有调度/配置/回调请求都被接受但不执行实际工作，不加载模型、不调度设备。
- 代码返回 interface version 1 / hash notfrozen，每次交易写日志。
- 这是 framework compatibility stub，不是 NPU runtime / NNAPI driver / hardware accelerator。

### 13.6 Light HAL：把 Guest 灯光请求桥接到 Host UI

已阅读 native/lightshal/lights_hal.c 与 build.sh。

- 为 Android 2.3–7.x legacy lights HAL；实现 hw_module_t / light_device_t 的简化 ABI。
- set_light 将 light type、ARGB、flash mode、on/off ms 格式化为文本行，非阻塞写入 /dev/aemu_lights FIFO；Host 可显示通知 LED / 电池 LED / backlight 状态。
- 没有 FIFO reader 时直接丢弃，不阻塞 Guest。
- 它不是 AIDL Lights HAL，也不控制 Host 物理背光；现代 Android AIDL light service 是否被替代，仍需按各 Guest image manifest 核对。

### 13.7 SoundTrigger3：AOSP 只有接口，本项目自写 stub，不是硬件实现

已阅读 native/soundtrigger3-stub/README.txt、service_main.cpp、patch_atomics.py。

- README 声明 Android 17 AOSP android-17.0.0_r1 有 soundtrigger3 V4 AIDL interface，但没有默认 service、init rc 或 VINTF manifest；服务、rc、manifest 是 Plus 自己编写。
- Service 的属性/回调注册可返回成功，但模型 load/start/stop/query/set 等操作均返回 OPERATION_NOT_SUPPORTED；它没有 DSP、音频模型或真实 SoundTrigger 功能。
- 使用 Zig + AOSP aidl compiler 编译；构建时链接空 stub libs，运行时依赖 Guest 真正库。
- README 明确提示 Zig libc++ headers 与 AOSP libc++ ABI 可能不匹配；需要验证 ABI、SELinux domain、service_contexts 和 VINTF。
- patch_atomics.py 依赖 pyelftools + capstone，通过检查两个 outlined atomic helper 的反汇编，替换 Zig 产生的自递归 helper 为 ldaxr/stlxr loop；它是对已发现二进制构建错误的后处理补丁，不是正常的长期编译方案。正确修复应在构建阶段使用 -mno-outline-atomics 或明确汇编实现。

### 13.8 Keymaster / generic HIDL HAL host：手写 ABI 调用，风险集中在 C++ ABI 假设

已阅读 native/keymaserhost/aemu-keymaster-host.c、native/halhost/aemu-hal-host.c、native/hidlcompat/hidlcompat.c。

aemu-keymaster-host.c：

- 是 32-bit ARM host launcher，用于 Guest 缺少可执行的 arm32 Keymaster 3.0 service binary 时，加载 android.hardware.keymaster@3.0-impl.so 和 interface library。
- 通过 dlsym 找 HIDL_FETCH_IKeymasterDevice、registerAsService、configureRpcThreadpool、joinRpcThreadpool 等符号。
- 手工构造 libc++ 32-bit short-string 布局传递 "default"，并依赖 ARM EABI 寄存器传参约定。
- 这不是 Keymaster 实现，也不绕过真实 Keymaster；它只是替代原 service main 的启动胶水。libc++ ABI / mangled name / Android 版本变化都可能使其失效。

aemu-hal-host.c：

- 泛化的 32-bit HIDL HAL launcher，当前宏分支为 Sensors 1.0 或 Audio 2.0（可选 effect/soundtrigger）。
- 用 dlsym 找接口库和 impl 库，调用 HIDL_FETCH_I...，再调用 mangled registerAsService。
- 同样手工构造 32-bit libc++ std::string 和 HIDL service startup，依赖目标 firmware 的确切符号、ABI、registerAsService 返回类型和库加载范围。
- 代码注释指出 Android 8.1 与 Android 9+ 的 configure/join RPC threadpool 符号所在库不同；实现会在 global scope / 多个库中查找。

hidlcompat.c：

- 导出三个人工定义的 mangled C++ symbol，补足 Android 15 firmware 的 libhidlbase.so 不再导出、但 VNDK 34 Audio HAL 7.0 impl 仍链接的函数。
- check(false) 触发 trap；两个 log helper no-op。只预加载到目标 Audio service。
- 这是符号兼容 shim，不是完整 libhidlbase，也不能用于任意 HIDL ABI 缺失。

### 13.9 本阶段总体判断

这些 HAL 的主要目标是“让 Guest Android framework 能启动并有合理的设备状态”，而不是在 Host 设备上真实提供所有硬件能力。需要把能力分类清楚：

- 有真实 Host 输入/数据源的桥接：GNSS location、radio config/SMS/voice state、lights UI signal。
- 有受限仿真的协议服务：Radio HIDL/AIDL、GNSS HIDL/AIDL。
- 纯 no-op / unsupported compatibility service：Power、NPU Scheduling、SoundTrigger3 stub。
- 启动胶水 / ABI compatibility：Keymaster host、generic HIDL host、hidlcompat。
- 不应将“ServiceManager 找得到服务”误认为“对应硬件能力已经存在”。

## 14. 下一阶段剩余工作

- [ ] 对 HIDL Radio 的每个 transaction 与 AOSP android.hardware.radio 1.0–1.4 .hal 文件逐个核对，确认 struct sizes、pointer/buffer object offsets、callback transaction code 和 response error。
- [ ] 对 AIDL Radio v5 锁定 LineageOS branch commit、七个 AIDL hash，验证 radio_aidl_gen.h 可确定性重生成；覆盖 203 methods 的实际 handler/default/unsupported 分类表。
- [ ] 在 Android 17 guest 实机跑 Radio AIDL v5，验证 SIM/registration/data-call/voice/SMS/indication 和 dual SIM 状态机。
- [ ] 对 GNSS HIDL 2.1 / AIDL v2 固定 AOSP source commit/hash，逐方法核对 callback parcelable、satellite array、location flags、NMEA timestamp 和 unsupported transaction。
- [ ] 对 Power AIDL V6/V7 直接对照 frozen AIDL / libbinder_ndk generated code，取消依赖反汇编手工推断的 transaction/SupportInfo layout。
- [ ] 对 NPU / SoundTrigger stub 的 VINTF declaration、service_contexts、SELinux domain、interface hash/version 做设备启动验证。
- [ ] 对 Keymaster / generic HIDL launcher 做 32-bit ARM ABI 自动测试：mangled symbol presence、std::string layout、ARM EABI 参数、返回值、libhidltransport/libhidlbase library location。
- [ ] 继续审计 Audio HAL、Sensors HAL、Camera HAL 3、Composer/HWC、GNSS host GPS manager、Radio host command service 和其他未完成目录。


---

## 15. 第六阶段：Guest64 各 Android API 版本源码分叉审计

### 15.1 版本目录不是一个统一源码模块

通过固定提交的 recursive tree，对 native/guest64/21..37 逐目录列举。目录名代表 Android API / Guest runtime 代际，build.sh 注释映射如下：

| 目录 | Guest Android 版本 | run64.c 字节数 | 行数 | blob SHA |
|---|---|---:|---:|---|
| 21 | Android 5.x | 129,219 | 2,288 | 8551b8e2638a1afd4cf7e99b6f1c8ca0e3c900ea |
| 22 | Android 5.x | 131,741 | 2,341 | 75565db83885580cadea450444063eba3848e56d |
| 23 | Android 6.0 | 136,371 | 2,413 | 4f57a0e293896acf6a30cbd51dc42551fca7fb65 |
| 24 | Android 7.x | 134,756 | 2,393 | d505a2dbee5aea30df4fb9dd972fe12f863534a3 |
| 25 | Android 7.x | 134,756 | 2,393 | d505a2dbee5aea30df4fb9dd972fe12f863534a3 |
| 26 | Android 8.x | 135,999 | 2,390 | 524df0de29d00fd550f40ba7a3fdaee8b55cca45 |
| 27 | Android 8.x | 139,279 | 2,451 | 1c6eddf715f0587f710e0b70f133844e53fd4763 |
| 28 | Android 9 | 142,725 | 2,505 | 6f3f974b93954ece2c550dd4434a79a83b7f1382 |
| 29 | Android 10 | 165,149 | 2,838 | 07e7c21a23aaadc6a3f25dcf0a9580dbd4be97ea |
| 30 | Android 11 | 159,298 | 2,720 | 1a59e4410b8c5860b1d0cd10bdc96e641884a1ff |
| 31 | Android 12 | 167,194 | 2,837 | 9b437ac19ff898214d20c077c3e1a3d47e6fb0e6 |
| 32 | Android 12L? | — | — | 目录下没有文件 |
| 33 | Android 13 | 170,831 | 2,900 | 5064cec0da81e0db47d532be2805533aa5c617c3 |
| 34 | Android 14 | 181,299 | 3,057 | c04299cb922d0e62abec896521556953a00da861 |
| 35 | Android 15 | 195,554 | 3,282 | 4ef6928ed53defdba6d6367ba093e480dfd03b3a |
| 36 | Android 16 | 196,783 | 3,289 | 535ce3bfb77374e0a4f8e30287147ee2c6a946fb |
| 37 | Android 17 | 213,959 | 3,544 | e2863bdf4228ffdeaaabe5759897d7445629cc79 |

核验结论：

- 目录 24 与 25 的 run64.c blob SHA 完全相同，不只是字节数相同。
- 目录 32 没有任何文件，build.sh 的版本注释也没有把 32 列为实际 build tag。
- 21–37 的 run64.c 不是一个文件的软链接或统一生成产物；它们是不同 blob 的独立源码副本。不能只读 37 就声称审查了所有历史 Guest API runtime。
- start.S 在各版本保持相同（969 bytes）；bclient.c 在 21–25 保持 31,575 bytes，26–28 改为 33,146 bytes，29–30 为 32,670 bytes，31–35 为 34,203 bytes，36–37 为 34,676 bytes；binderd.c 在 21–36 为 36,842 bytes，37 增长到 38,695 bytes。
- 目录文件随版本演进：22 增加 EGL/GLES wrapper 和 Exynos gralloc；23 增加 Qualcomm gralloc；28 增加 Gatekeeper default adapter；30 增加 OMX store host；34 增加 SoundTrigger stub/host；37 增加 hwservicemanager 和 host test。

### 15.2 run64.c 的功能增长轨迹

按版本源码中的函数和模块标记对比（这是源码结构聚类，不是完整逐行 diff）：

- 21：核心 native runner、路径 rootfs 重定向、seccomp/SIGSYS syscall mediation、ashmem、proc/maps、netlink、framebuffer/input、进程身份视图。
- 23：新增/强化 GLES2 对 32-bit app 的路由；ashmem protection mask 改为 memfd inode 共享状态，避免 Host SELinux 拒绝 fchmod 导致 framework 启动失败。
- 28：增加 netlink attr 构造等功能，并继续适配 Android 9 service/runtime 行为。
- 29：run64.c 体量明显增加，出现 zygote child identity tracking、/proc status/uid/gid 映射、ION ioctl 模拟、library bootstrap、Guest process id persistence 等功能。
- 30：增加 OMX store host；对应目录多出 omxstore_host.c。
- 31/33：继续补齐 Android 12/13 的运行时兼容、内存映射和系统服务需要的行为。
- 34：加入 SoundTrigger host/stub integration。
- 35/36：继续扩展 dmaheap/dmabuf/ION、AHB/gralloc metadata、ring-buffer stand-in、SELinux attr/status page 与 ART JIT dual mapping 等兼容路径。
- 37：进一步增加 Guest Android 17 的 hwservicemanager support、NPU service socket path 兼容、SELinux attr file fstat semantics 等；run64.c 到 3,544 行，hwservicemanager.c 单文件 52,948 bytes。

这些源码注释大量记录真实系统启动故障和逐次修复，例如 SELinux status page 探测、Android 14 libselinux 对 service_contexts 的 R_OK 检查、ART JIT memfd dual-view、32-bit ioctl ABI 和 NPU manager 对 Unix socket path 长度的限制。这些是项目自行适配的迹象，但“注释写明修复了某故障”仍需对应测试或 log 作为验证证据。

### 15.3 Build 方式和架构边界

native/guest64/build.sh 逐 tag 进入对应目录，使用 NDK clang 静态构建 run64.c + start.S，固定 IMAGE_BASE 为 0x2000000000；编译 flags 包括 -static -nostdlib -ffreestanding -fno-builtin -fno-stack-protector -mno-outline-atomics，并为 seccomp filter 保留特定 syscall execution mapping。另行构建 binderd64；若版本目录存在 EGL/GLES wrapper、gralloc adapter、nativewindow stub 等，再单独构建到 engine assets。

这证明 Guest64 的关键兼容能力不是单独 run64.c 就能完整表达：它与同版本目录的 bclient/binderd、各类 gralloc wrapper、Host daemons、assets tree fixer、SELinux/TUN service 和启动环境存在跨模块耦合。

**安全/隔离结论不变：** run64.c 虽然执行 Guest ARM64 ELF 原生指令，但 Guest 进程使用 Host Linux kernel。固定地址映射、seccomp syscall interception、伪造 /proc 与设备接口并不会创建独立 Guest Kernel。所有版本的安全边界仍必须以 Host app sandbox、seccomp filter coverage、文件描述符隔离和可绕过 syscall 的完整审计为准。

### 15.4 必须继续完成的版本级工作

- [ ] 对 16 个实际 run64.c blob 做完整语义 diff，按函数级记录新增/删除/变更，而不是只比较字节数。
- [ ] 对 bclient.c 21–37 的 6 个不同 blob 做事务协议差异审计；特别核对 32/64-bit Binder ioctl、flat object、FD、transaction buffer、mmap 和 death notification。
- [ ] 对 binderd.c 21–36 与 37 两个版本做完整 diff；37 的新增 hwservicemanager 路径和 binder daemon 交互需要确认是否改变旧 Guest 协议。
- [ ] 对 22/23/24/25/26/27 的 EGL/GLES/Exynos/QCOM gralloc wrappers 逐文件阅读，核验它们对应的 vendor ABI、句柄布局、fd ownership、buffer mapping 和跨进程生命周期。
- [ ] 对 28 gatekeeper_default.c、30 omxstore_host.c、34 sound_trigger_stub.c、34 soundtrigger_host.c 做逐文件审计。
- [ ] 对 37 hwservicemanager.c 52 KB 源码与 hwsm_host_test.c 做逐方法、VINTF、manifest、service registration、death callback、lazy start 和 SELinux 权限核验。
- [ ] 对所有版本的 seccomp filter BPF 长度、syscall allow/trap/deny 列表和 SIGSYS handler 参数做自动化导出与对照测试。


---

## 16. 第七阶段：Audio / Sensors / Camera HAL generations / HWC display stack

### 16.1 Audio HAL：旧 32-bit 与 Android 11 LP64 两条独立 ABI 实现

已阅读：native/audiohal/audio_hal.c、audio_hal_v2.c、aemu_audio_abi.h、build.sh、build-zig.sh、tests/abi-check.c、tests/abi-smoke.c、tests/v2-host-smoke.c。

**Android 4.2–4.4 的 audio_hal.c**

- 手写 AOSP KitKat audio HAL 结构布局，不依赖 Android headers；针对 HTC AudioFlinger 与 AOSP AudioFlinger 结构差异作了说明和适配。
- 输出 PCM16 stereo 48 kHz 到 /dev/eac FIFO，由 Host AudioOut/AudioTrack 播放。
- 输入从 /dev/aemu_mic Unix socket 接收 Host AudioRecord 采集的 PCM；无 Host reader 时按实时节奏返回静音，避免 Guest recording stream 卡死或空转。
- 只支持明确的一组格式/采样率/声道组合；音量、master volume、master mute 等部分接口返回 ENOSYS，offload/direct output 不支持。
- 文件包含 Android 4.2/4.3/4.4 的条件 ABI 分支；不是一个适用于所有 Android 4.x vendor 的通用 HAL。

**Android 11 LP64 的 audio_hal_v2.c**

- 依赖 aemu_audio_abi.h 中自定义的 LP64 ABI declarations，头文件注释称其与 AOSP android11-release 的 hardware/libhardware/audio.h/system/media audio headers 对照。
- tests/abi-check.c 编译本地 ABI 与真实 AOSP headers 两次，比较 sizeof、offsetof、常量；这是比手写后直接运行更可靠的 ABI 检查。
- 输出 PCM16/stereo/48 kHz 到 /dev/eac；输入 PCM16 mono/stereo 通过 /dev/aemu_mic 与 /dev/aemu_mic_ctl。
- 使用 CLOCK_MONOTONIC 绝对 deadline 控制 pacing，减少 drift；FIFO 写满最多等待约 20 ms 后丢帧，麦克风没有数据时补静音；standby 会重置 clock。
- 头文件和实现把私有状态放在公开 stream struct 之后，并将未支持的 optional slots 留 NULL，避免 AudioFlinger 把后续版本结构字段误认为有效函数指针。
- host smoke test dlopen glibc build，检查模块、ABI slots、PCM FIFO、pacing、mic path 和错误接口；另有 32-bit ARM runner 测试。仍需在目标 Guest bionic 和真实 audio service 上测试。

**来源与限制**

- 结构布局和常量来自 AOSP android11-release headers；音频桥、FIFO transport、pacing、静音 fallback 和适配代码是 AEmulator 自己实现。
- build scripts 用 Zig/NDK 和临时 stub libraries 构造 DT_NEEDED / undefined symbols；必须在最终 APK assets 检查没有把空 stub .so 当成运行库。
- 这只是 PCM transport HAL，不是完整 Android Audio HAL 7/ AIDL Audio Core 实现，也没有 DSP、低功耗音频、hardware effects、offload、MMAP/AAudio 等完整能力。

### 16.2 Sensors HAL：独立编写的 ARM32 legacy poll-device ABI

已阅读：native/sensorhal/README.md、sensors_hal.c、build.sh、tests/smoke.c、tests/run.sh。

- 面向 Android 2.3–7.1 标准 legacy sensors poll-device ABI 0.1，源码注释标明 AEmulator Sunset 自行实现，非 OEM driver fork。
- Host 提供 accelerometer、magnetic field、gyroscope；HAL 仅公布 Host 真正存在的传感器，不虚构缺失设备。
- 通过 /dev/aemu_sensors transport 获取 samples，保留自然设备坐标轴、原始 monotonic nanosecond timestamps 和 accuracy；Host registration demand-driven，最多 50 Hz，VM offscreen 时暂停。
- 额外支持手动旋转屏幕模式：关闭 Host sensor bridge 时只提供一个 synthetic accelerometer，四个自然方向使用静止重力向量；不提供 synthetic gyro/magnetometer。
- README 引用 AOSP Gingerbread/KitKat sensors.h 与 Nougat SensorDevice.cpp 作为 ABI 参考，声明 GPL-3.0；ABI 描述是参考而不是导入 AOSP 源码。
- host test 覆盖 transport/lifecycle，并有 ARM32 sizes/offsets compile-time checks；README 明确要求 device/ROM testing，因为 vendor frameworks 可能有非标准 ABI。
- 这是 Host sensor passthrough / orientation adapter，不是虚拟 IIO 设备或 Guest Kernel sensor driver。

### 16.3 Camera HAL1 / Camera HAL3：固定帧 legacy bridge 与真实 Host Camera2 passthrough 并存

已阅读：

- native/camerahal/README.md、abi.h、transport.h、camera_hal.c
- native/camerahal-n64/README.md、camera_hal.c、camera_hal3.c、camera_hal3_host.c、camera_tags_aosp.h
- native/camerahal-legacy/camera_hal_cs.cpp、camera_hal_gb.cpp、camera_hal_hc.cpp、fetch-headers.py、host_client.c、host_client.h
- native/camerahal-aidl/camera_aidl_service.c、host_core_a.h、host_core_b.h、sync-core.sh、README.md

**旧 Camera HAL1 / API 1–4**

- camerahal/camera_hal.c 是 AEmulator 自有 HAL1 module，使用 CAM1/CAM2 HostCameraBridge Unix socket transport。
- 早期固定 640x480 NV21 preview，Host 回传 JPEG still image；Guest 负责 gralloc/render/callback/EXIF orientation。
- 2026-10 后增加 video recording：六个 shared-memory slots，NV21 转 I420，release_recording_frame 释放 slot；全部 slot 占用时 drop frame。
- 2026-12 的 CAM2 passthrough 扩展让 Host 返回实际相机参数、支持应用请求的分辨率/FPS/zoom/flash/focus/exposure 等；仍受 machine camera spec 限制。
- 只有用户开启 Host camera 设置、授予运行时权限且 VM Activity resumed 才能实际打开 Host camera；后台/VM stop/boot failure 会关闭 session/socket。
- camerahal-legacy 的三份 C++ 实现分别面向 Cupcake/Donut API 1.0、早期 1.1 和 Android 1.5/1.6 API 2；使用对应 CyanogenMod frameworks/base 历史 headers，由 fetch-headers.py 追溯下载；通过 host_client.c 复用 HostCameraBridge。
- 这不是从 Sony/Samsung camera vendor driver 复制而来；但旧 CameraHardwareInterface ABI 和头文件来源需要随 fetch-headers.py 的 tag 固定并校验。

**Camera HAL1/3 适配的 N64 固件**

- camerahal-n64/camera_hal.c 面向 Android 4.0–7.x Camera device API 1.0；Guest 连接 /dev/socket/aemu_cam，Host 发送 RGBA/NV21/JPEG 帧；代码明确不支持 video recording、torch/flash 等能力。
- camerahal-n64/camera_hal3.c 面向 Android 12+ Camera HAL 3.3，固定 640x480 host frame，经 Guest metadata/stream buffers 返回；IMPLEMENTATION_DEFINED→RGBA8888、YCbCr_420_888→NV21、BLOB→JPEG，其他尺寸 nearest-point scale；worker 按序处理 capture requests，metadata 通过 libcamera_metadata.so 创建。
- camerahal-n64/camera_hal3_host.c 是 Host passthrough Camera HAL 3.2/3.3/3.4；使用 CAM2 transport，读取 Host Camera2 characteristics 并应用 machine camera spec，支持应用配置的流尺寸（列举到 4K）、FPS、zoom、flash、focus、exposure、真实 autofocus 和 JPEG still capture。
- camera_tags_aosp.h 是生成/摘取的 Android 8.1 camera_metadata tag constants；源码注释说明后续 release 主要追加 tags，但仍需对目标 Android API tag set/hash 做核对。
- camerahal-aidl 是 Android 13+ AIDL camera provider/device service；上一阶段已确认其 Parcel/Binder service 是自有实现，host core 由 camera_hal3_host.c 的内容同步生成，不是独立 camera stack。

**风险与验证要求**

- CAM1/CAM2 协议含 length、dimensions、JPEG payload、timestamp 和多帧/多 slot；需要对 max frame size、整数溢出、短读、半关闭、客户端并发、release_frame double-free、VM pause/stop race 做 fuzz 和 stress。
- HAL1/HAL3 metadata 中的 available sizes、FPS ranges、3A states 和 vendor tags 必须与 Host 实际 camera capabilities 一致，不能只返回“converged”就宣称所有 3A 功能真实可用。
- 真实 Host camera permission 和 lifecycle 管理是应用层能力；Guest HAL 不应绕过用户授权。
- 旧 camera HAL 头文件抓取脚本使用 branch/tag fallback；若 upstream refs 变化，需保存每个 header 的 commit SHA 与 license。
- N64 HAL3 fixed frame path 与 host passthrough path 是不同模式，不能将其 capability 混为一谈。

### 16.4 HWC1 software overlay / HWC2 vendor adapter / AOSP HWC2-on-1

已阅读：

- native/hwchal/hwc.c、layers.h、build.sh、build-zig.sh、build-zig64.sh、test_layers.c
- native/hwcomposer/hwcomposer.c、build-zig.sh
- native/composer32/README.md、Android.bp、composer_service.cpp、composer_impl.cpp、build.sh、build-zig.sh

**hwchal/hwc.c：HWC1.2 framebuffer composer**

- Guest EGL/GLES 走软件 renderer 时，纯 RGBA copy/blend layer 且无 scaling/rotation 可被识别为 overlay；用 NEON 在 Guest 侧 blend，减少 SurfaceFlinger GLES 全屏合成成本。
- 其他 layer 和其下方 layer 留给 SurfaceFlinger 合成到 framebuffer target；最终 frame 通过 /dev/graphics/fb0 供 app 的 screen view 显示。
- 当 GLES bridge 为 SurfaceFlinger 提供 Host GPU context 时，HWC 可以将所有 layer 留给 SurfaceFlinger，Host 直接显示 Host GPU buffer，不在 Guest 逐像素合成。
- buffer 尺寸/格式从 grallocwrap/note.h 自定义 metadata 读取；依赖对应 gralloc note 和 GL bridge common structures。
- 有 32/64-bit builds；32-bit Guest 下 vendor composer service 可能由 QEMU ARM path 执行，使用 vendor/lib/hw 的对应 ABI。
- 它不是 GPU virtual device；是 Guest display composition HAL 和 framebuffer/Host surface integration。

**hwcomposer/hwcomposer.c：HWC2 adapter 对特定 MediaTek HWC3 调用约定的兼容**

- 文件开头记录了真实 guest log 发现的 MediaTek HWC3 adapter 行为：不调用标准 HWC2 CREATE_LAYER / SET_CLIENT_TARGET descriptors，而通过 getFunction() 请求 vendor descriptors 79/81/85/86。
- 实现 createLayer、setClientTargetSlotCount、setClientTarget、setExpectedPresentTime 等 vendor function slots。
- 还修复 HWC2 output array API 与 MediaTek adapter 的 std::vector ABI 不一致：getDisplayConfigs / getChangedCompositionTypes / getReleaseFences 等入口按 libc++ vector 的 begin/end/end_cap 布局写回。
- 增加对 NULL output pointers、错误 device pointer 的防御；源码记录多个 SurfaceFlinger blank screen / Scudo abort / SIGSEGV 故障和对应修复。
- 支持一个 display/config、software vsync、framebuffer presentation；不是通用 HWC2/HWC3 实现，vector ABI 兼容代码高度依赖目标 MediaTek adapter 的确切 libc++ ABI。
- 应对 vector layout 的手写实现做 Android 版本、libc++ ABI 和 allocator ownership 检查；跨 allocator free / 错误对象类型会导致堆损坏。

**composer32：AOSP HWC2-on-1 passthrough 适配层**

- README 指明它面向 Android 13 / kernel tag 33 的 32-bit-only Qualcomm Wear OS 4 固件；该固件没有可运行的标准 composer service，OEM SDM composer 需要真实显示硬件。
- composer_impl.cpp 的 HIDL_FETCH_IComposer 调用 AOSP HwcLoader::load()，通过 HWC2On1Adapter 把 native/hwchal 的 HWC1 device 包装成 HWC2.1 IComposer。
- README 将 composer_impl.cpp 对应到 AOSP hardware/interfaces/graphics/composer/2.1/default/passthrough.cpp；Android.bp 在 AOSP android-13 tree 编译。
- composer_service.cpp 是项目自写 service main，用 dlopen/dlsym/mangled names 调用 HIDL interface registerAsService；为处理 firmware HIDL library -fno-rtti 不导出 type_info，手工导出三个 RTTI type_info symbols；还预加载 libfmq 并转发 EventFlag create/delete。
- README 明确最初“未编译或运行”，后续修复记录也不能代替当前设备实测。此模块仅为 HWC1→HWC2 compatibility adapter，不是 AOSP HWC2 implementation 的完整 fork，也不实现真正 display controller。

### 16.5 本阶段总体判断

- Audio / Sensor / Camera 的主要职责是把 Host 设备能力桥接到 Guest framework；Guest 看到的是 HAL device/API，但底层数据仍来自 Host。
- Camera HAL1/3 有多个代际、固定帧和 host passthrough 模式；必须按 Guest Android API 与 camera service ABI 精确选择，不能共用一个 binary 或假设 vendor ABI 统一。
- HWC1/HWC2/HWC3 adapter 的关键是 buffer handle、format/stride、acquire/release fence、composition type 和 libc++ ABI；这比单纯“能显示一张图”更重要。
- ZeroDroid 真正 Guest Kernel VM 应把 display/GPU/Camera/Audio/Sensor 设备接口设计成明确的 virtual device 或 Host service boundary；不能把这些 native userspace HAL shim 当作 VM device model。

## 17. 下一阶段剩余工作

- [ ] 对 audio_hal.c 的所有 Android 4.2/4.3/4.4 conditional ABI branch 做 AOSP header diff；对 audio_hal_v2.c 的实际 bionic import 和 PCM pacing 做真机测试。
- [ ] 对 sensor transport 的完整消息格式、Host sensor manager lifecycle、坐标变换、timestamp clock domain 和 offscreen pause/resume 做端到端验证。
- [ ] 对 camerahal-n64/camera_hal3.c 与 camera_hal3_host.c 的 metadata tag table、stream configuration、buffer format、3A result 和 vendor tags 逐字段比对 AOSP Camera3 HAL 3.2/3.3/3.4。
- [ ] 对 camerahal-legacy 的 CM1.0/1.1/1.5 headers 记录准确 commit，验证不同版本 C++ ABI 和 callback thread behavior。
- [ ] 对 HostCameraBridge CAM1/CAM2 transport 加入 fuzz、并发、权限、帧长度、暂停/恢复和 VM stop race tests。
- [ ] 对 hwcomposer MediaTek std::vector ABI 适配做不同 libc++ 版本的 binary layout 验证，并证明所有输出 vector 的内存由正确 allocator 管理。
- [ ] 对 composer32 的 AOSP source revision、Android.bp dependency closure、RTTI objects 和 libfmq EventFlag ABI 进行 reproducible build / device test。
- [ ] 审计最终 assets 中所有 Audio/Camera/HWC binaries 的 DT_NEEDED、SONAME、ELF class、ABI 和 build-id，防止临时 stub library 或错误架构二进制混入。


---

## 18. 第八阶段：Guest shims / Project A ADSS / legacy platform compatibility / V3D software GPU

### 18.1 xattrshim：为 QEMU ARM32 Guest 伪造 xattr 兼容，不是 SELinux

已阅读 native/xattrshim/xattr_shim.c。

- LD_PRELOAD 拦截 32-bit bionic Guest 的 getxattr/lgetxattr/fgetxattr/setxattr/lsetxattr/fsetxattr。
- 先调用宿主真实 syscall；只有内核返回 ENOSYS 才进入模拟。
- security.selinux 返回固定 label；其他 getxattr 返回 ENODATA；setxattr 成功但不保存。
- 第二项功能：对 QEMU user-mode 在进入 Host 前就拒绝的 NETLINK_NETFILTER 等 family，重试为 NETLINK_KOBJECT_UEVENT，让 runner 提供模拟 socket，供 netd 的 NFLogListener 等初始化。
- 文件头明确写出“Guest no SELinux”；因此它只解决 installd restorecon/xattr 调用兼容，不能提供 SELinux 强制访问控制或持久 label store。
- 适用对象是 32-bit ARM Guest under QEMU，不是 guest64 native ARM64 runner 的通用实现。

### 18.2 guestshim x86：独立 raw int 0x80 preload 适配，不是 ARM shim 的逐字节复用

已阅读 native/guestshim/aemushim_x86.c、ashmem_x86.c、binderguard_core.h、vinput.h、netmgr.h、uevent.h。

- aemushim_x86.c 是 32-bit x86 Guest 的 raw int 0x80 shim，处理 /proc/self/fd/readlink/getsockname 隐藏 Host path、xattr、seccomp、SO_MARK、alarm clock、touchpad/keyboard、virtual console 等；源码明确列出 ARM shim 的 power/mount/execve script/netmgr 等其他 hook 并未全部 port。
- ashmem_x86.c 用 memfd_create + ftruncate 替代旧 ashmem_create_region；解决 libcutils 只接受字符设备 stat 的旧检查。
- binderguard_core.h 把 Binder foreign object 过滤逻辑抽成无系统调用的可测试核心；当 daemon 错误地把另一个进程的 BINDER_TYPE_BINDER pointer/cookie 原样交给接收者时，清空 binder/cookie 并返回 null binder，避免 libbinder 把远程进程地址当本地 IBinder* 解引用；并维护 BC_FREE_BUFFER 与原 daemon buffer accounting 对应。
- vinput.h 为 mouse/keyboard、S-Pen、Xperia Play slider、generic gamepad 生成 EVDEV 节点行为；设备节点由 App 创建为空节点，open 返回与 App 的 socket，EVIOC* 查询由 shim 回答。
- netmgr.h 通过 peer Unix socket path 识别 AEmulator netmgr descriptor，并处理网络管理消息；身份依赖 socket peer name，不应只靠 fd number。
- uevent.h 把 NETLINK_KOBJECT_UEVENT 请求转换成 App 侧 Unix socket，向 Guest 注入 power_supply 等内核 uevent 格式；Host 不提供服务时回退到 engine 原来的模拟行为。
- 这些文件是项目自己的 syscall / ioctl / protocol compatibility 代码；Binder object safety fix 只覆盖它识别的 transaction object pattern，仍需配合 binderfuzz 和实际 daemon protocol 做验证。

### 18.3 Project A / Windows 10 Mobile ADSS：静态逆向协议 + GLES command translation

已阅读 native/guestshim/adss.h、adss_br.h、adss_gl.h、adss_gl_core.h、adss_gl2.h、adss_gl2_tab.h、adss_gl_rc.h。

**adss.h：**

- 为 Windows 10 Mobile “Project A” Android 4.4 ArcadiaArm firmware 模拟 Microsoft ADSS bus driver 与 system proxy。
- 从 services.odex/framework2.odex/libandroid_runtime 逆向出 /dev/adss open/ioctl 的 register server/connect/wait client/zygote about-to-fork 语义。
- Host helper thread 在同一 Guest process 内充当 Windows system proxy，模拟 RAT control v2 与 channel negotiation。
- 不依赖 Windows kernel/Hyper-V，也没有实际 ADSS kernel driver；是 Linux process 内部的用户态 IPC emulation。

**adss_gl.h / adss_gl_core.h：**

- 逆向 libOpenglSystemCommonHyperv.so 中 AdssOglClient 和 lib_renderControl_enc.so 的 command buffer protocol。
- Guest 创建共享 section/memfd、注册 handle、写入 command ring；Host thread 读取 ring 并回答 renderControl command。
- 原始实现先解决 SurfaceFlinger/EGL 初始化、EGL config/version/string、framebuffer parameter；源码注释明确当时 GL commands 被消费并丢弃，“Nothing is drawn yet”。
- epoll 的 EPOLLPRI 语义用 private pipe 转换，因为普通 socket 不产生该事件；ioctl wake/clear signal 由 shim 模拟。

**adss_gl2.h / adss_gl2_tab.h：**

- adss_gl2_tab.h 是生成表，标注由 tools/gen-gl2-xlate.py 从固件 libGLESv2_enc.so 与 native/glbridge/g_api.h 生成，覆盖 208 个 emugl opcodes（2048..2255）。
- adss_gl2.h 解析 firmware payload schema，重新编码成现有 Open GL bridge command；shader source、client-side vertex arrays、element draws、部分 query 等由手写特殊逻辑处理。
- 这不是从 Windows/ANGLE/Vulkan 源码 fork 的 GLES implementation，而是对特定固件私有 command protocol 的 translator。

**adss_gl_rc.h：**

- 试图把 renderControl surface/buffer 分配与 native/glbridge GLES renderer 连接：Guest/Host buffer registry、memfd backing、frame readback、CPU framebuffer present。
- 文件头明确标记“Not verified: nothing here ran on a device”。因此目前只能视为未完成的设计/实验代码，不能称为已实现的 Project A GPU 加速。
- ZeroDroid 可研究它的 private command protocol reverse engineering 和 GL bridge reuse，但必须重写为真实 VM shared memory / virtio-gpu / Vulkan backend 的设备模型。

### 18.4 adss_gl2_tab.h 的来源与许可证核验要求

生成文件注释说明输入为固件私有 libGLESv2_enc.so 和项目自有 GL bridge g_api.h；这意味着输入 encoder 本身是闭源固件二进制，不是公开上游源码。后续需要保存：
- 目标固件版本/Build fingerprint；
- encoder ELF SHA-256；
- gen-gl2-xlate.py commit/hash；
- bridge g_api.h hash；
- 生成文件与输入版本的对应关系。
不要把“生成的 header 是文本源码”误认为它的 opcode/schema 来源也是开源的。

### 18.5 Broadcom BCM2153x V3D software execution engine

已阅读 native/bcmgpu/bcmgpu.h 与 native/bcmgpu/v3demu_core.h。

- bcmgpu.h 通过 aemushim.c 的 open/openat/ioctl/close hook 模拟 Broadcom BCM2153x 的 /dev/gememalloc、/dev/v3d、/dev/cache-ops。
- gememalloc 使用一个跨进程共享的普通文件作为物理内存池，物理地址映射为固定 base + file offset；池头保存共享 allocator metadata 与 spinlock，buffer handle fd 可让 app/SurfaceFlinger 映射同一页。
- /dev/v3d ioctl 收到 bin list/render list 和 physical addresses 后，直接调用 v3demu_core.h 软件执行。
- v3demu_core.h 是 1,506 行纯计算 V3D/QPU emulator：解析 tile binning / tile rendering control lists，decode QPU fragment programs 为 vector micro-ops，执行 texture/TMU/TLB、triangle edge rasterization、tile clear/load/store、RGBA/RGB565、blend/dither/YUV→RGB 等。
- 源码注释说明它不是按 firmware shader checksum 做特判，而是执行指令/命令语义；但支持范围有明确简化：没有 depth/stencil、MSAA、culling、部分 T/LT format 以 raster storage 表示、QPU condition flags 不完整等。
- 这属于项目自有的 Broadcom V3D software device emulator；其指令语义来源于公开 Broadcom V3D 文档和 firmware command-list reverse engineering（本次读到的文件未给出一个直接 fork 的完整上游仓库）。需继续核验 QPU ISA version 与目标 BCM2153x firmware 真实实现的对应关系。
- 可作为 ZeroDroid 的软件设备模型研究案例，但它只覆盖特定旧 Broadcom GPU command subset，不是通用 Android GPU virtualization。

### 18.6 sfv3d：给旧 SurfaceFlinger 二进制插入软件 V3D composer

已阅读 native/sfv3d/v3dsoft.c、corner_table.h。

- 目标是 Samsung GT-S5302 / BCM21553 类 Android 2.3 固件，其 SurfaceFlinger 通过 V3D_Compose_Impl::TextureCompose 直接提交 /dev/v3d，缺设备时 Create() 返回 NULL 导致首帧 crash。
- v3dsoft.c 是 freestanding Thumb/no-libc/no-FP 实现；tools/patch_sf_v3d.py 将其函数体注入 firmware libsurfaceflinger.so 中 V3D calls 的位置。
- 它读取 DisplayHardware/NativeBuffer/gralloc handle 的硬编码字段偏移，调用软件 rasterizer/texture compose 并输出 framebuffer。
- 依赖精确 firmware binary layout；升级 SurfaceFlinger/libui 或 vendor private_handle_t 后，偏移可能失效。
- 本质是 firmware-specific binary patch + software composition，不是可移植 HWC 或 GPU kernel driver。

### 18.7 Revue / Logitech Google TV / Intel CE4100 shims

已阅读 native/revue-shims/aegr_shim.c、libGLES_CM_stub.c、libclock_control_stub.c、libgdl_stub.c、libgma_stub.c、libismd_audio_stub.c、libismd_core_stub.c。

- aegr_shim.c 为 glibc 2.7 的 Logitech Revue Intel CE4100 firmware 提供 bionic symbol compatibility：__errno/gettid/atexit、atomic helpers、pthread mutex symbol rename、operator new/delete、__page_size；它同时承接被 patch 的 DT_NEEDED names。
- libGLES_CM_stub.c 提供 28 个 firmware 所需但软件 renderer 不导出的 GLES1 symbols，全部 no-op；并非 GLES1 implementation。
- libclock_control_stub.c、libgdl_stub.c、libgma_stub.c、libismd_audio_stub.c、libismd_core_stub.c 是 Intel GDL/GMA/ISMD 硬件接口 stub；没有 /dev/gdl/ISMD hardware，许多调用一律返回 success，少数返回零化 EDID/audio capability。
- 这些 stub 只能让 Revue firmware 部分服务通过加载/初始化阶段；它们不实现 HDMI plane、Intel media pipeline、audio DSP 或真实 hardware acceleration。
- 这些模块属于特定 Logitech Revue firmware compatibility work，与主流 ARM Android GSI runtime 关联较低。

### 18.8 其他小型兼容层

**apwrap/apwrap.c + tramp.S**

- 针对 Samsung Android 4.x AudioPolicyService 给出的 stream IDs 超过 AOSP 4.3 AUDIO_STREAM_CNT=10 的问题。
- 包装 AOSP libaemu_apaosp.so 的 create_audio_policy，外部表扩展到 40 slots；大于 AOSP stream ID 映射到 MUSIC 或 drop，其他函数通过 40 个 ARM Thumb trampolines 转发真实 policy table。
- 依赖目标 AOSP/Samsung audio_policy struct slots 与 ARM32 trampoline ABI；不是通用 audio policy service。

**allocsvc/allocator_service.cpp**

- 替代 Android 8.x HIDL IAllocator 2.0 service main：dlopen firmware interface/impl，通过 mangled getService/registerAsService 注册 firmware 自带 passthrough IAllocator。
- 不是 allocator 实现；真实 gralloc 仍由 native/grallocwrap 或 Guest firmware 提供。手工触碰 sp<> / libc++ std::string 内存布局，需要按目标 libc++ ABI 验证。

**hostjni/hostjni.c**

- Host JNI 通过 dlsym 调 android_fdsan_set_error_level，并把进程全局 fdsan error level 设置为 DISABLED；注释称为解决 libglbridge freopen(stderr) 与 Android unique_fd ownership 冲突。
- 同时把 guest process 继承的 RLIMIT_STACK 上限降至 8 MiB，避免 Android 6 bionic 对 stack bounds 的误判。
- 这确实能绕过 fdsan abort，但全局禁用 fdsan 会隐藏真实 fd ownership/double-close 错误；比“relax fdsan”描述更宽。建议改为 WARN_ONCE，或只在目标 fd ownership 交接处修复，不要整个 VM process disable。
- dhdrun.c 是 Issue #15 的开源 dhdrun 替代；slot.c 是 libdhdslot.so 的开源替代，用 JNI 接收 argv/env/log path 并启动 binderd/glserverd worker。

**tscompat/tscompat.c**

- 提供 VNDK 28 libhwbinder.so 在 Android 15+ VNDK 34 libcutils/libutils 不再导出的 thread_store_get/thread_store_set/androidSetThreadName。
- 参考 AOSP Android 9 libcutils/threads.c 的 thread-local store 语义，使用 pthread key 和 spinlock；作为 vendor namespace 中 libhwbinder 的兼容依赖，不是完整 libcutils/libutils。

### 18.9 本阶段结论

- guestshim 和 xattrshim 是 syscall / preload / ABI compatibility layers，不能创建新的 kernel namespace、SELinux LSM 或虚拟硬件隔离。
- ADSS、Broadcom V3D、Revue shims 都是针对特定旧固件的 reverse-engineered emulation；其中 Project A GPU 和部分 Revue hardware stub 明确尚未设备验证或仅返回成功。
- bcmgpu/v3demu_core.h 是这一组中最接近完整软件设备模型的模块，但只覆盖特定 Broadcom V3D command/ISA subset。
- apwrap、allocsvc、hostjni、tscompat 属于 loader/service/ABI glue，不应误认成完整 HAL/driver。

## 19. 下一阶段剩余工作

- [ ] 对 guestshim/aemushim.c、aemushim_x86.c 的完整 syscall filter/hook table 做逐系统调用对照；检查 raw syscall 是否有未覆盖的路径绕过。
- [ ] 对 binderguard_core.h + binderfuzz + actual libbinderd_kk transaction trace 做协议状态机验证，确保只清除 foreign binder objects，不破坏 legit local object lifecycle。
- [ ] 对 ADSS command ring、shared section、renderControl payload parser、GL2 opcode table 做 malformed command fuzz；特别检查 ring wrap、payload length、shared handle lifetime、multi-process buffer registry 和 fd reuse。
- [ ] 对 adss_gl_rc.h 做独立实现/设备验证；当前源码注释明确未运行，不应计入已验证功能。
- [ ] 对 bcmgpu/v3demu_core.h 的 QPU opcode coverage、firmware shader corpus、tile-list parser 边界和共享 allocator 跨进程同步做 differential testing。
- [ ] 对 sfv3d patcher 记录 firmware binary SHA、每个 patch offset、原始函数反汇编和 patch postcondition；当前硬编码 struct offsets 必须有 build fingerprint gate。
- [ ] 对 Revue stubs 列出每个导出符号、调用方、返回语义和是否会导致后续服务错误地认为硬件存在。
- [ ] 对 hostjni 禁用 fdsan 的改动提出替代方案并测试 fd ownership；检查 Android 10–17 bionic fdsan API 行为。
- [ ] 对所有小型 shims 建立 build-target → ELF → install path → process LD_PRELOAD / DT_NEEDED 的端到端映射。


---

## 20. 第九阶段：x86-64 Guest HALs / Keymaster remote endpoint / additional sensor compatibility

### 20.1 x86-64 audio service

已阅读 native/x86_64/audio/service.cpp、hidlgen_logstub.cpp。

- service.cpp 是 AOSP android.hardware.audio@2.0-service 的精简 service main：注册 IDevicesFactory 2.0 与 IEffectsFactory 2.0 passthrough service。
- 注释说明它服务于 x86-64 engine；Android 10/11 libaudiohal 在尝试 6.0/5.0/4.0 后会找到 2.0。
- 它是 service main glue，不是 audio HAL implementation；实际实现由 engine assets 中的 impl libraries 提供。
- hidlgen_logstub.cpp 把 Android logging API 写到 stderr，aborter 仍会 abort；属于缺少 liblog exports 时的兼容 stub，日志优先级/缓冲语义与真实 liblog 不完全相同。

### 20.2 x86-64 Composer passthrough

已阅读 native/x86_64/composer/composer_impl.cpp。

- 对应 AOSP hardware/interfaces/graphics/composer/2.1/default/passthrough.cpp / HwcLoader::load()，但删去 HWC2On1Adapter / HWC2OnFbAdapter。
- 原因是 x86-64 engine 自己的 native/hwcomposer 已经是 HWC2 device，不需要再把 HWC1/gralloc 包成 HWC2。
- 仍使用 AOSP HIDL IComposer/HwcHal passthrough machinery；需要固定 AOSP android-10/11 branch 的准确源码 revision 和依赖头文件。
- 它是 AOSP passthrough loader 的裁剪版本，不是自写 HWC2 device，也不是 GPU driver。

### 20.3 x86-64 Health HAL：host battery sysfs adapter

已阅读 native/x86_64/health/service.cpp、sysfs.h。

- 面向没有 /vendor Health HAL 的 system-only x86-64 Guest（README 以 Android 11 SDK image 为例）。
- 服务注册 IHealth/default，读取 HostBatteryBridge 持续更新的 /sys/class/power_supply 节点。
- 模仿 AOSP health@2.0 default Health.cpp 的 registerCallback 初始状态推送、update callback、缺失节点返回 NOT_SUPPORTED 和每 10 秒轮询。
- 不是 Guest 独立电池/充电控制器；是 Host battery state 的 HIDL service projection。
- sysfs.h 将文件读取与 HIDL 分离，可在 host smoke test 独立测试；仍需核对 sysfs values 的单位、health@2.0 enum 和 Android BatteryService 状态机。

### 20.4 x86-64 Keymaster remote answerer：使用软件 Keymaster 实现，却可配置报告 TEE level

已阅读 native/x86_64/keymaster/aemu-keymaster-answerer.cpp。

- Guest 的 android.hardware.keymaster@4.1-service.remote 是 client：通过 vsock CID_HOST:2 / port 或 /dev/hvc1 tty 连接 Guest 外部 Keymaster service。
- 它使用 Cuttlefish kiwi firmware 的 12-byte little-endian KeymasterChannel frame（cmd/is_response/payload_size），不是 stock Cuttlefish 8-byte bitfield frame。
- AEmulator answerer 作为另一端，通过 Unix socket/PTY 接收请求，并调用 Guest firmware 自带的 AOSP software Keymaster implementation：AndroidKeymaster + PureSoftKeymasterContext；依赖 libkeymaster_portable / libkeymaster_messages / libpuresoftkeymasterdevice。
- 它没有自己的 TPM/TEE，也没有真实 secure hardware。默认 level 参数为 tee，源码说明这是“HAL 前端报告的 security level”；可以选择 software。
- **安全语义必须明确：** 如果默认以 TEE security level 对 Guest framework/应用报告，但实际由 PureSoftKeymasterContext 软件 master key 包装 key blobs，这会把软件安全等级伪装成 TEE 语义。即便仅用于 emulator，也应默认报告 SOFTWARE，只有显式、清晰标记的兼容测试模式才允许覆盖。
- 固定 software master key 让 key blobs 跨重启继续有效；这不是硬件密钥保护，不能把它描述成安全存储或 StrongBox。
- 需要核对 AOSP system/keymaster source revision、Cuttlefish firmware client protocol commit、Keymaster 4.0/4.1 command table、payload bounds 和 response validation。

### 20.5 x86-64 sensors_none

已阅读 native/x86_64/sensors_none.c。

- 旧 Android passthrough sensors service 要求 hw_get_module("sensors") 成功，随后才注册 ISensors/default。
- 该 module 返回零个 sensors，poll() 阻塞，避免服务因缺 module 重启或 poll loop 空转。
- 这是“无传感器”的空 HAL，不是模拟加速度计或 Host sensor bridge。

### 20.6 x86-64 custom Bionic CRT and minimal AOSP headers

已阅读 native/x86_64/gralloc2/crt_begin.c、crt_end.c、dso_handle.c、hidlgen_logstub.cpp、inc/hardware/hardware.h、inc/hardware/hwcomposer2.h、inc/cutils/native_handle.h。

- crt_begin.c/crt_end.c/dso_handle.c 提供 Zig 构建动态 executable/shared object 所需的 Bionic _start / __libc_init / constructor arrays / __dso_handle；其结构参考 AOSP bionic crtbegin/crtend，不是完整 CRT。
- inc/hardware/hardware.h、hwcomposer2.h、native_handle.h 是为 HWC/Gralloc build 取出的最小 ABI declarations，文件注释明确是 AOSP header 的 minimal stand-in。
- hwcomposer2.h 以 Android 12 HWC2.4 descriptor values 为基准，并说明部分 descriptor 对照 Guest log / HIDL composer@2.4；必须按实际 Guest target API level 固定 header revision。
- hidlgen_logstub.cpp 为 HIDL generated code 缺少 Android log symbols 提供 stderr-backed stubs；不是 liblog 替代品。

### 20.7 native/sensorshal 与 native/sensorhal 是两套不同实现

已额外阅读 native/sensorshal/sensors_hal.c：

- sensorshal 是 Android 2.3–7.x 的 legacy sensors module，主要只提供一个 Host accelerometer，通过 /dev/aemu_sensors FIFO 传递固定 16-byte records。
- 按 ro.build.version.sdk 选择 device API 0.1 / 1.1 / 1.3；支持 Xiaomi/Miui batch/flush layout 特例。
- native/sensorhal 则是 2026-10 新写的 Sunset host motion HAL，legacy poll-device ABI 0.1，支持 host accelerometer/magnetometer/gyroscope、natural-device axes、monotonic timestamps、50 Hz cap、offscreen pause 和手动 rotation synthetic accelerometer。
- 两者不能当作同一文件的重复副本：它们的传感器数量、transport、API layout 和产品设置行为不同。需要在 engine tree fixer 中核实每个 Guest tag 最终安装哪一个 binary，避免两套 HAL 同时争抢 /dev/aemu_sensors。

## 21. 下一阶段剩余工作

- [ ] 为 x86-64 Keymaster answerer 增加强制 SOFTWARE level 默认值，并验证 framework / KeyMint 兼容性；对所有命令 payload 长度、序列化对象、错误 response 做 fuzz。
- [ ] 对 Health HAL 的 sysfs path / units / status / capacity / current / voltage / temperature 做端到端校验。
- [ ] 对 x86-64 composer/audio service main 锁定 AOSP branch/commit 和 HIDL version/hash。
- [ ] 对 minimal Bionic CRT 与 AOSP crtbegin/crtend 对照，验证 .preinit_array/.init_array/.fini_array 和 C++ static destructor 顺序。
- [ ] 对 x86-64 sensors_none 与 sensorhal/sensorshal 的 TreeFixer selection 做 ROM matrix 测试。


---

## 22. 第十阶段：QEMU 8.2.4 patch series 的完整编号盘点与关键安全语义

### 22.1 Patch series 实际数量与编号

对 native/qemu_kk_new_aemuplus/patches 执行 GitHub contents inventory，并对现存 patch 文件读取头部说明、目标文件路径和 hunk 范围：

- 实际文件数：111。
- 编号范围：0001–0113。
- 缺少编号：0053、0092（不是两个额外补丁，也没有在当前目录中找到对应文件）。
- 每个 patch 的 Git blob SHA 已由上游 GitHub tree/contents 返回；报告固定基准仍为提交 98576099b268ccd6fc6c4cce848b77b8e6c71da6。
- README 要求按编号顺序应用到 QEMU v8.2.4 pristine source。当前阶段完成了全部 patch 文件名/路径/hunk 的 inventory，并对关键补丁阅读了完整内容；这还不是在 pristine tree 上逐个实际 apply 的结果。

### 22.2 Patch 主题分组

| 主题 | 相关补丁 | 核心改动 |
|---|---|---|
| ELF / loader / mmap | 0001、0003、0004、0046、0047、0097、0098、0110、0111 | 零长度 PT_LOAD、mmap_min_addr 探测、Guest writable roots、mprotect 错误可见、MADV_DONTNEED 清 TCG translation、ashmem readonly mmap、READ_IMPLIES_EXEC 和 legacy fetch-read-exec、Guest mmap base |
| Guest exec / process lifecycle | 0005、0032、0035、0037、0038、0064、0070、0071、0099、0105 | execve 重入 qemu、fork/clone lock、crash/stack trace、return address filter、installd dexopt queue、exit code log、脚本 shebang、self-queued signal、exec identity |
| Binder / TLS / identity | 0006、0007、0008、0010、0017、0020、0022、0025、0028、0039、0094、0095 | Guest Binder ioctl/mmap、legacy TLS slot fault、Guest UID/GID/capability model、peercred Guest identity、proc thread/owner/cmdline/fd filtering |
| 文件系统与 sysroot 隔离 | 0012、0015、0018、0026、0027、0030、0031、0040、0041、0063、0065、0067、0068、0075、0076、0079、0083、0109 | AF_UNIX path translation、路径重定向、statfs、write roots、mount/umount no-op、隐藏 Host paths、目录 owner、sdcard path containment、rooted path resolution、proc root/cwd/exe links、fwinit /dev tree |
| Network / netlink / DNS | 0014、0019、0021、0042、0043、0044、0045、0057、0058、0069、0089、0106 | Netlink fallback/ACK/dump、socket buffer fallback、HTTP/DNS proxy、netlink kernel-like replies、SO_MARK、qtaguid、SELinux netlink silence、SuperSU socket mapping |
| 权限与 Host syscall 安全 | 0016、0023、0024、0029、0030、0072、0073、0074、0101 | chown/setpriority/unshare/mlock forgive、mount/umount 不调用 Host syscall、危险 Host calls 阻断、未允许 syscall 返回 ENOSYS、rlimit raise compatibility |
| Guest kernel-visible init surface | 0077、0078、0080、0081、0082、0084、0085、0086、0087、0088 | Guest process name/start log/property log/reboot log/kmsg append、selinuxfs /proc attr/xattr/SO_PEERSEC |
| CPU / TCG / signal / architecture | 0009、0033、0034、0036、0048、0049、0050、0051、0052、0054、0055、0056、0091、0098、0102、0103、0104、0108 | ARM cacheflush return/invalidation、old-kernel SMC write faults、TB jump cache、page exec watch、TCG jump tracing、bad instruction tracing、no-write-trap option、TCG optimizer toggle、Guest CPU count、sigsuspend mask、Thumb PC/sigreturn、x86 crash report/SYSENTER、odd Thumb PC |
| SELinux daemon integration | 0113 | QEMU process connects aemuseld; daemon-backed policy, process registration and exec domain transition |

说明：上表按补丁名/README 说明归类；个别补丁同时修改多个层，分类是便于研究的主题归纳，不代表互斥。

### 22.3 关键实现结论与风险

**A. QEMU Guest Binder 是新增的设备 syscall mediation，不是 Linux Binder driver**

- 0006 在 open/ioctl/mmap/close 四个入口截获 /dev/binder。
- Guest Binder ioctl number 先转换为 uint32_t，避免 0xc0186201 等负数被符号扩展后无法匹配。
- 实际事务与 buffer 由新增 guest_binder.c 处理，再通过 binderd 用户态 daemon 完成。
- 需要进一步检查 Binder mmap page ownership、fd passing、32-bit pointer layout、fork、looper/death notification 和 host fd reuse；QEMU linux-user 并未因此出现独立 Guest Kernel Binder driver。

**B. Guest identity 与 Host identity 明确分离，但不是安全边界本身**

- 0008 改 getuid/getgid 等返回 Guest identity；0010 将 setuid/setgid/setgroups/capset/capget/prctl securebits/keepcaps 纳入 guest_ids.c 状态模型。
- 补丁说明 Host 权限仍由 Android app sandbox 决定，Guest 的 uid=0 不会改变 Host process 的 app UID 或获得 Host root。
- 0017 改 SO_PEERCRED 返回 Guest peer identity；0020 /proc/self/task 只列 Guest threads；0039 /proc/<pid>/cmdline 使用 Guest command line。
- 必须确保每个 fd/socket/proc path 的 guest-owner mapping 与真实 Host process ownership 不混淆；不能用 Guest root 作为宿主授权依据。

**C. 文件系统隔离并非简单 chroot**

- QEMU util/path.c 改写 guest paths 到 rootfs；0004 为 /data /cache /mnt /tmp 等 writable roots 即使目标不存在也映射到 Guest tree。
- 0063 增强相对路径、..、proc/self/root/cwd 等路径解析；0067/0068/0095 对 proc links、task paths、thread-self 和 Host paths 做特殊处理。
- 0041 明确防止 /mnt/sdcard 路径逃逸；0109 为 /cust、/preload、/persist 等 firmware top-level paths 建立 Guest roots。
- 需要对所有 syscall path consumers（openat/stat/access/readlink/rename/link/symlink/unlink/execve/socket/connect/chdir/realpath/proc fd）做差分测试，不能只审计 open()。

**D. Mount/umount “成功”不代表真的挂载**

- 0027 / 0030 / 0072 使 mount/umount 在指定 Guest 路径/模式下不执行 Host syscall，部分分支返回成功或合成结果。
- 这避免 Android app seccomp 拦截 mount/umount 使 qemu 进程被杀，但 Guest mount namespace 并不存在。
- Guest 的 /proc/mounts、statfs、设备节点和 SELinux fs surface 必须与这些 no-op 的状态保持一致，否则会出现“mount 成功但数据/权限/挂载传播实际不存在”的语义差异。
- 这些行为不能被移植到 ZeroDroid 的真实 Guest Kernel VM；真正 Guest Kernel 应在 Guest mount namespace 内执行 mount。

**E. Host-dangerous syscalls 被拦截，未列入 allowlist 的 syscall 返回 ENOSYS**

- 0073 的说明将 mount/umount 之外的危险 Host calls 纳入 deny list；0074 对未在允许列表中的 syscall 返回 ENOSYS，避免把未知 Guest syscall 直接交给 Host kernel。
- 这是重要的安全设计，但安全性取决于 allowlist 的完整性、架构 syscall number 处理和是否有 ioctl/prctl/socketcall 等间接入口绕过。
- 需导出所有 TARGET_NR 分支并与 Host seccomp allowlist 比对，检查错误返回是否能被 Guest 误认为成功。

**F. 代码执行与 TCG translation coherence 有历史兼容例外**

- 0047 处理 MADV_DONTNEED 后的 TB invalidation；0048–0052 增加 executable page watch、return address trace、ARM bad instruction 和 write-watch 诊断。
- 0051 提供 GUEST_NO_SMC，按 Guest 明确请求 cacheflush 来使 translation invalidation，而不是始终捕获写 executable pages；默认关闭。
- 0098 对无 PT_GNU_STACK 的旧 ARM ELF 处理 READ_IMPLIES_EXEC；0111 对极早期 firmware 的 fetch-read-exec 行为做兼容。
- 这些功能修复旧 Android runtime/JIT/PixelFlinger，但会改变 W^X 与 executable mapping 语义；必须只在对应 Guest firmware profile 下启用，不能默认放宽所有 Guest。

**G. SELinux 有两个运行模式，报告此前需要区分**

这是本阶段对前文的补充修正：

1. **Legacy fallback（旧 0084–0089）**：guest_selinux.c 文件头明确写“SELinux ALL ALLOWED”；它创建 selinuxfs 外观、class/perms 字典、proc attr、xattr、SO_PEERSEC 等，但 access transaction 返回所有 permission bits，policy load 指向 /dev/null。该模式只是 permissive compatibility layer，不执行真正 policy decisions。
2. **Daemon mode（0113，2026-12-09 加入）**：当 GUEST_SELINUX_SOCK 设置且 GUEST_SELINUX_MODE != disabled 时，QEMU guest_selinux.c 通过 aemusel_client.c 连接 aemuseld；policy decision、task contexts、labels、selinuxfs 和 exec domain transition 从 native/aemu_selinux daemon 取得。daemon 使用 libsepol 解析 Guest 自己的 binary policy 或 CIL policy。
3. 因此不能笼统说 Plus 的所有 QEMU SELinux 都是 permissive；它已经增加 daemon-backed policy mode。但它仍是 Host 用户态 SELinux compatibility engine，不是 Guest Kernel LSM。
4. **fail-open 风险**：sd_client() 连接 daemon 失败时返回 NULL；sd_touch() 直接返回、sd_ctx_of_pid() 回退 u:r:init:s0、sd_attr_write() 返回 ENOSYS、guest_selinux_prog() 因 c==NULL 直接返回且不执行 exec transition。若启动配置了 daemon socket 但 daemon 未启动/不可达，当前观察到的代码路径并未强制拒绝 Guest 启动。Enforcing profile 必须在 VM boot 前做 daemon readiness gate，并在运行期间 daemon crash 时 fail closed。
5. 0113 仅在 main() 启动处调用 guest_selinux_prog(exec_path)；需要验证所有 re-entered execve / script interpreter / child process 路径都触发 domain transition，不能只依赖初始启动入口。

### 22.4 Patch series 的供应链与验证要求

- 111 个补丁需要在 QEMU v8.2.4 pristine source 上按顺序应用；仅凭 patch 文件存在不能证明所有补丁能应用。
- 0053 和 0092 缺号需要在 patch application script 中明确处理，不能简单假设连续编号 1..113。
- 需保存 pristine QEMU archive SHA-256（README 给出 f446b29757094234c7a766a47af3d35a93d62d331f03befffd2e969d1c05ea56）、下载 URL、校验结果、patch list SHA256SUMS、每个 patch apply status 和最终 tree diff。
- patch 文件使用混合风格的 unified diff（部分有说明文字和手工 hunk），必须验证 patch tool 参数、strip level、空行和顺序依赖。
- 当前未在本轮环境中实际下载/构建完整 QEMU v8.2.4 源码，因此尚不能声称 111 个补丁已经全部成功应用或可重现构建。

## 23. 下一阶段剩余工作

- [ ] 在 QEMU v8.2.4 pristine tree 上按实际 patch list 应用 111 个补丁，保存每个 patch 的成功/失败状态和最终 diff。
- [ ] 对 0001–0113 的每个 hunk 生成 machine-readable manifest：patch → upstream file → function/symbol → behavior → test case。
- [ ] 审计 0073 dangerous host calls / 0074 ENOSYS allowlist，导出 syscall matrix，覆盖 ARM32/x86-32 所有 TARGET_NR。
- [ ] 审计 path.c 所有 path-consuming syscall，构造 symlink traversal / proc fd / cwd/root / relative dirfd / rename/unlink / execve / unix socket fuzz corpus。
- [ ] 检查 0027/0030/0072 mount/umount no-op 与 guest_fwinit mount table、statfs、device nodes 是否一致。
- [ ] 检查 0051 GUEST_NO_SMC、0098 READ_IMPLIES_EXEC、0111 FETCH_READ_EXEC 的默认值和 profile gating。
- [ ] 为 0113 daemon mode 加 boot readiness gate、runtime health check、RPC timeout 和 daemon crash fail-closed 行为。
- [ ] 验证 daemon mode 的每条 execve/re-exec/script interpreter 路径均应用 domain transition；缺少 file label、policy load fail 或 context lookup fail 时的语义必须明确。
- [ ] 对 QEMU aemusel_client.c SCM_RIGHTS 处理检查 MSG_CTRUNC、多 FD、异常 ancillary、FD close 和 reconnect；对 RPC payload 长度/操作码做 fuzz。


---

## 24. 第十一阶段：Guest preload shim 的剩余实现与设备协议

### 24.1 aemushim.c 是多个系统调用兼容层的总入口

已完整读取 native/guestshim/aemushim.c（1,651 行）并抽取函数/调用入口。

- 32-bit ARM bionic Guest 的 LD_PRELOAD library，使用 -nostdlib 与 raw syscalls，只依赖 guest environ 和少量符号。
- 文件头明确：mount/umount/swapon/reboot/settimeofday 等 Host app seccomp 禁止的接口会被替换为成功/no-op；Guest 认为操作完成，但 Host kernel 并没有执行。
- 处理 execve/execv/execvp 的 #! script interpreter；兼容 Guest /proc/self/fd、maps、cmdline、meminfo、storage、OOM 和 Host path hiding。
- 包含对 Binder transaction ordering/ownership 的补偿逻辑、Power HAL requests、MTK devmap ioctl、input/vibration/trackball、netmgr、Bluetooth UART/socket 和 Windows Project A ADSS 的 include hooks。
- 它不是一份小型 libc；是跨 syscall/ioctl/fd/socket 语义的兼容总层，任何新增 hook 都可能影响所有 Guest 进程。
- mount()/umount()/swapon()/reboot() 等 no-op 成功语义与 QEMU patch 的 mount/umount interception 需要按实际加载顺序核对，避免双重拦截或错误返回值。

### 24.2 mtkdrvb.h：为 MediaTek 驱动提供寄存器值模拟

已阅读 native/guestshim/mtkdrvb.h。

- 目标 MT6589 firmware 的 libmtk_drvb.so；open /dev/devmap 后通过 ioctl 0x80046401 读取寄存器 index/value。
- 对特定 register index 返回符合该驱动自检条件的值（chip code bits 8..15 为 0x64/0x65；另一个寄存器 bits 0x388 匹配 0x80/0x88）。
- 对 /dev/mtk_disp 的检查通过特定位跳过。
- 这是设备身份/寄存器兼容模拟，不是实际 MediaTek devmap driver；任何使用这些寄存器值进行硬件安全判断的 Guest 代码都可能被误导。

### 24.3 trackball.h：socket-backed evdev trackball

已阅读 native/guestshim/trackball.h。

- 对 /dev/input/aemu-trackball open 时连接 Host /dev/aemu_trackball socket。
- 用 socket peer name 识别 descriptor，使 dup/fork/close 后仍能确认其属于 trackball，而非仅用 fd number。
- ioctl 回答 evdev device capability / identity；read/poll/epoll/select 由真实 socket readiness 提供。
- 这是 Host input event bridge，不是 Guest Kernel input driver。

### 24.4 vibration.h：Legacy vibrator 请求桥接

已阅读 native/guestshim/vibration.h。

- 将旧 vibrator API 请求转换为 VIB1 12-byte packet，发送到 Host /dev/aemu_vibrator。
- 每次请求建立独立 SOCK_STREAM connection，发送 op + milliseconds 并等待 Host ack，保持顺序语义。
- 使用 poll 重试限制等待时间，避免永久阻塞 Guest。
- 它是 host haptic service bridge，不实现 Android vibrator kernel driver 或现代 AIDL Vibrator HAL。

### 24.5 btsock.h：BlueZ 4 Guest Bluetooth socket / HCI UART bridge

已阅读 native/guestshim/btsock.h。

- 面向 Android 2.3–4.1 BlueZ 4 Guest；Host Android kernel 拒绝 app 的 AF_BLUETOOTH，Guest 本身也没有 Bluetooth kernel。
- Guest 的 AF_BLUETOOTH socket 被转换成 Unix socket；data channel 传 HCI events / RFCOMM bytes，control channel /dev/aemu_btctl 处理 bind/connect/listen/ioctl/options。
- 用 abstract Unix peer name token 识别 socket，支持 fork/dup/close 后重新识别。
- 对 Broadcom BT UART firmware，/dev/ttyHS0 转成 H4 byte stream socket；baud/flow-control/flush 等 terminal ioctl 被兼容处理。
- Host app 的 BlueZKernel.kt 负责控制器/协议后端；这不是 Linux Bluetooth stack 或 HCI kernel driver 的完整 Guest 实现。
- README/头部声明没有 Host service 时连接失败后回退真实 syscall；需要验证 fallback 是否可能意外访问 Host Bluetooth socket，以及 token 的权限/伪造防护。

### 24.6 property-client.h：同步 legacy Android property set ACK

已阅读 native/guestshim/property-client.h。

- 将 Android 2.x–4.x __system_property_set 改为同步 Unix socket request/ack，Host 侧 socket close 代表 property write completion。
- 默认 timeout 5000 ms；避免旧 property protocol 250 ms best-effort ACK 早于 Host publish sys.settings_*_version，造成 Guest Settings 缓存负值。
- 明确规定 timeout 不得报告写入完成。
- 这是 Guest property client compatibility adapter；仍需核对 key/value 长度、Host property service authorization、并发写入排序和 property area generation。

### 24.7 true.S：空 iptables/ip6tables 替代程序

已阅读 native/guestshim/true.S。

- 只有 _start，直接 exit(0)。
- 用来替代 Android Guest 的 iptables/ip6tables，因为当前 QEMU/native engine 没有真正的 Guest netfilter kernel；netd 将 iptables 失败视为 NetworkManagementService 致命错误。
- 这只让初始化检查通过；不创建防火墙规则、NAT、filter table 或真实网络隔离。
- Guest VPN/firewall/NetworkPolicy 行为不能据此认为已实现。

### 24.8 本阶段结论

这些 shim 将 Guest OS 期待的 kernel API 语义映射到 Host socket、文件、daemon 或 no-op。它们的价值在于让旧 Android userspace 能在没有 Guest Kernel 的进程模型里继续启动；代价是部分成功返回不代表真实副作用。对 ZeroDroid 的真正 VM，应该把需要的能力移入 Guest Kernel/virtual device model，而不是继续扩大 syscall faker。

## 25. 下一阶段剩余工作

- [ ] 对 aemushim.c 每个 exported libc symbol 建立 hook table：原始 syscall、触发条件、真实 Host syscall 是否执行、成功/失败语义、调用模块。
- [ ] 对 aemushim.c 内 Binder ordering workaround 与 binderguard_core.h 统一审计，检查不同 Guest Binder daemon 版本的 protocol 7/transaction layout。
- [ ] 对 adss.h + adss_gl.h + adss_gl2.h 的 Host implementation / JNI entrypoint / socket lifecycle 做全链路 source trace。
- [ ] 对 btsock.h 控制包、token、HCI UART、accept/close/dup/fork 状态机做 fuzz 和 Bluetooth host service integration test。
- [ ] 对 mtkdrvb.h 的模拟寄存器值标注适用 firmware build fingerprint，防止误用于其他 MTK SoC。
- [ ] 对 property-client.h 的 Host property server 端实现、ack 时序、权限和超时行为做端到端验证。
- [ ] 对所有 no-op kernel APIs 建立 manifest，区分“兼容成功”与“真实功能已实现”，避免 UI/ROM capability reports 过度承诺。
