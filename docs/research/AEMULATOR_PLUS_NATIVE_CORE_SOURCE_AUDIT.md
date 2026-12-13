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
