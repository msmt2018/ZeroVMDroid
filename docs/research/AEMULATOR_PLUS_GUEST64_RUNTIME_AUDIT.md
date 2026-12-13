# AEmulator Plus ARM64 Guest Runner 源码审计（阶段性）

> 审计对象：`somerandomusernam2/AEmulator-Plus`  
> 固定上游提交：`98576099b268ccd6fc6c4cce848b77b8e6c71da6`  
> 审计范围：`native/guest64/37/run64.c` 与其直接包含/协作的 `kfeat.h`、`selinux64_state.h`、`vmount.h`、`tunemu.h`。  
> 状态：本报告记录已读取源码的实现事实、可从代码直接推出的风险及仍需动态验证的事项；不代表整个 `native/guest64` 目录或所有 API 版本已完成审计。

## 1. 源码身份与 SHA

| 文件 | 上游 blob SHA | 审计状态 |
|---|---|---|
| `native/guest64/37/run64.c` | `e2863bdf4228ffdeaaabe5759897d7445629cc79` | 已读取完整文件内容；本报告聚焦关键路径 |
| `native/guest64/kfeat.h` | `999babd6e5e427c781e507172237a4d97c95dfea` | 已读取主要实现 |
| `native/guest64/selinux64_state.h` | `e2ee5f70a40453c723e6c8c859ae975f97376e92` | 已读取完整文件 |
| `native/guest64/vmount.h` | `eeb609f43b889635659d7e6c0f23b274989b5a87` | 已读取实现片段；需继续逐函数审计 |
| `native/guest64/tunemu.h` | `e04c0054bacfa989949e811c2c8b74f4850f71` | 已读取主要实现 |

注意：这里的 SHA 是 Git blob SHA，不是 SHA-256。当前尚未对每个文件计算本地 SHA-256，也未完成父仓库/上游祖先仓库逐文件 diff。

## 2. 执行模型：Native ARM64 runner，不是 Hypervisor VM

`run64.c` 文件头直接说明：Guest ARM64 程序在 ARM64 手机上原生运行，Guest 保留自己的 linker 与 bionic。Runner 自身不使用 libc，Guest 拥有线程指针。Runner 通过 seccomp filter 将一部分必须呈现 Guest 世界的系统调用转入 SIGSYS handler；映像映射区（`IMAGE_BASE`）发出的系统调用可以通过过滤器并直接到达宿主内核。

从源码可以确认：

- 没有独立 Guest Kernel、Stage-2 页表、虚拟 GIC 或 hypervisor VM boundary。
- Guest 进程的 CPU 执行、调度、内存管理和未被拦截的系统调用都依赖宿主内核。
- `g_uid/g_gid` 等字段是 Guest 可见身份状态，不等价于独立 kernel credential namespace。
- `isaemu.h` 所代表的指令补齐只是有限指令 fallback，不能据此称为完整 CPU emulator。
- 对 ZeroDroid 而言，这条路径可用于研究 syscall mediation、rootfs 兼容、Binder/TUN 用户态桥和旧固件适配；不能作为需要独立 Guest Kernel 的生产 VM 后端，也不能替代 AVF/KVM/Gunyah/GZVM。

## 3. 路径隔离：当前最需要优先验证的安全边界

### 3.1 词法规范化并不等于 symlink containment

`norm()` 将 Guest 绝对路径中的重复斜线、`.`、`..` 做词法规范化；`xl_x()` 再把规范化后的路径拼接到 `g_root`。这能阻止纯字符串形式的 `/../../...` 越过 root 前缀。

但从已读取的 `xl_x()` 路径可见，它把拼接后的 Host 路径交给内核处理，并未在该函数中实现逐段 `openat(O_NOFOLLOW)`、目录 fd walk 或 `openat2(RESOLVE_BENEATH|RESOLVE_IN_ROOT)` 一类的 symlink containment。

**待验证的高优先级风险：** 若 Guest rootfs 内某个符号链接指向绝对路径，Host VFS 对绝对 symlink target 的解析可能从 Host 的 `/` 开始，而不是从 `g_root` 开始；若 symlink 链中包含 `..`，也不能仅凭最初路径的词法规范化证明最终解析仍在 root 内。是否能实际越界还取决于系统调用拦截路径、宿主 app 权限、目标目录权限及后续 handler 的二次处理，必须用受控 rootfs 做 PoC 验证，当前不将其写成已利用漏洞。

**建议测试矩阵：**
1. rootfs 内绝对 symlink 指向 Host 临时目录；
2. rootfs 内相对 symlink 经多级 `..` 指向 root 外；
3. symlink 链中间组件被并发替换（TOCTOU）；
4. `openat`、`stat`、`readlinkat`、`renameat`、`linkat`、`execve`、xattr 和目录枚举分别走相同 containment 规则；
5. Guest 通过 dirfd + 相对路径、proc fd 路径、magic link（如适用）尝试逃逸。

修复方向应是基于 dirfd 的组件解析和拒绝逃逸，而不是继续叠加字符串前缀判断。对于允许挂载/绑定的 Guest 路径，应在统一的 VFS mediation 层实施策略。

### 3.2 /proc、/sys 和设备节点存在显式 Host passthrough

`xl_x()` 对 `/proc` 与 `/sys` 采用“rootfs 内文件优先，否则返回原始 Guest 路径”的策略。源码注释说明这会让部分缺失节点落到手机本身的 procfs/sysfs；并对 selinux、power、cgroup 等路径做特殊处理。另有 `host_dev()` 对 null/zero/full/random/urandom/tty/ptmx/pts 等节点放行。

这是有意的兼容设计，但也意味着不能把 Guest 视图描述成完整独立 procfs/sysfs/device namespace。需要逐项建立允许列表，尤其检查：
- `/proc/self`、`/proc/<pid>`、`/proc/<pid>/fd`、`/proc/<pid>/maps`、`/proc/sys`；
- `/sys/class`、`/sys/devices`、`/sys/fs`；
- `/dev/pts`、`/dev/ptmx` 和其他 Host device fd；
- Host 内核版本、进程、设备标识、挂载信息、权限信息是否通过 fallback 暴露给 Guest。

不能仅凭“过滤了部分 proc/task 项”就认定 procfs 信息泄露面已封闭。

## 4. 内核能力探测与 stand-in（kfeat.h）

`kfeat.h` 采用 fork 子进程执行 feature probe，避免未知 syscall 被宿主 app seccomp policy 以致命信号处理时杀死 Runner。结果缓存到 rootfs 的 `/dev/.aemu-kfeat`，缓存 key 基于 `uname` 中 release/version/machine 字段的 FNV-1a hash。当前能力列表包括：

| 能力 | 源码策略 |
|---|---|
| `F_SEAL_FUTURE_WRITE` | 缺失时用用户态 ashmem read-only 标记和 mmap 检查模拟部分语义 |
| `statx` | 不伪造，留给 Guest 自身 fallback |
| `close_range` | 缺失时提供 stand-in |
| `pidfd_open` | 不伪造 |
| `membarrier` | 不伪造 |
| `userfaultfd` | 不伪造 |
| `MADV_WIPEONFORK` | 缺失时追踪区域并在 fork-style clone 子进程中清零 |
| `clone3` | 缺失时尝试映射到旧 clone 路径 |

### 4.1 已确认的设计优点

- probe 在 fork 子进程中运行，降低未知 syscall 对主 Runner 的直接影响。
- cache 文件通过临时文件写入再 rename，避免正常写入中断产生半成品结果。
- 对 pidfd、membarrier、userfaultfd 等跨线程/跨进程语义较强的能力选择不伪造，避免仅返回成功却无法兑现语义。
- `MADV_WIPEONFORK` stand-in 不只是返回成功，还尝试在子进程中清零被登记的内存范围。

### 4.2 待验证问题

1. **probe 结果受 seccomp policy 影响。** 当前注释强调未知调用可能触发 SIGSYS，但 probe 结果也可能受 seccomp 返回 errno、LSM、设备策略或宿主内核配置影响。特别是 `clone3` probe 将“不是 ENOSYS”视为 syscall 存在；若策略对它返回 EPERM，这不一定代表 Guest 可获得原生 clone3 语义。需要对每种 probe 的 errno 分类和策略拒绝场景做测试。
2. **缓存 key 没有显式包含宿主 app 的 seccomp policy 身份。** 同一 rootfs 在不同宿主进程/安装包策略下复用缓存时，探测结果是否仍适用需要验证；至少应确认缓存作用域和版本迁移规则。
3. **用户态 stand-in 的语义边界。** `MADV_WIPEONFORK` 的登记表有固定容量（源码定义 `KF_WIPE_MAX 64`），且注释承认 unmap 后同地址重新映射可能被误清零。需要确认表满、范围重叠、fork 失败、clone flags 组合和多线程并发场景。
4. **ashmem read-only 标记是跨进程文件标记。** 需测试 fd 传递、fd 复用、标记文件权限、异常退出残留、多个 Guest UID 并发及恶意伪造 memfd 名称等情况。
5. 不应把这些 stand-in 统称为“完整兼容新内核”。它们只覆盖明确列出的部分行为。

## 5. SELinux 状态接口（selinux64_state.h）

该头文件定义全局 daemon state：`on`、`mode`、Unix socket 路径、连接 fd、连接所属 PID、当前已注册任务 PID、锁以及 status page fd。注释明确 `mode` 是“informational”，取值 0 permissive / 1 enforcing。

结论：
- Guest SELinux 需要结合 `selinux64.h`、daemon RPC、QEMU 32-bit task registration 和实际 policy decision 一起判断。
- 仅看到 `mode=1` 或状态页就不能证明所有系统调用、文件访问、Binder 事务都受到完整 enforcing 约束。
- 本轮没有完整审计 `selinux64.h`、daemon 对应实现和每个 exec/脚本解释器/translator 分支；因此不对 64-bit SELinux enforcement 完整性作通过结论。
- 必须重点测试 daemon 不可用、连接中断、status page 失效、子进程 fork/exec、脚本 interpreter、32-bit translator 和 daemon 重启期间的 fail-open/fail-closed 行为。

## 6. Guest mount 与设备节点（vmount.h）

`run64.c` 包含 `vmount.h`，并通过 `vm_init()`、`vm_rewrite()`、`vm_exe_put()` 等接口把挂载视图纳入路径映射。vmount 头文件说明它试图在没有 Guest Kernel 的情况下，给 Guest 提供用户态可见的 bind mount、tmpfs、设备节点及 whiteout 等行为。

这类机制本质上是 Runner 管理的用户态 mount table / 路径重写，不是 Guest VFS mount namespace，也不是宿主 mount syscall 的安全隔离替代品。需要继续审计：
- mount table 的并发读写和原子更新；
- bind/rbind 的子挂载复制、覆盖优先级和 mount propagation；
- tmpfs 的容量、inode、权限、xattr、rename/unlink 语义；
- mknod/whiteout 的设备号、权限与文件类型验证；
- mount source/target 的 symlink containment；
- Guest 对 `/proc/mounts`、`statfs`、`statx` 的观察是否与实际重写表一致；
- mount table 文件损坏、版本升级、崩溃恢复。

## 7. TUN / VPN 兼容（tunemu.h）

`tunemu.h` 将 Guest 打开 `/dev/net/tun` 或 `/dev/tun` 的操作转成连接 `tund` 的 Unix `SOCK_SEQPACKET` socket；Guest 的 TUNSETIFF、TUNGETIFF 和部分接口配置 ioctl 通过自定义消息协议转发。IP packet 随后通过 socket 在 Guest Runner 与 `native/tund` 之间传输。

源码注释明确记录了边界：
- 不是 Host 的真实 `/dev/net/tun`，也不是 Guest kernel TUN driver。
- 部分 ioctl 被接受但不实际配置，例如若干 persist/owner/group/offload 等操作返回成功。
- 仅覆盖 TCP、DNS 和部分 UDP/IPv6 捕获路径；ICMP、UDP-Lite、raw sockets 等路径会被拒绝。
- UDP 多 peer 的接收源地址语义与真实 TUN 不同；文档指出 source address 会表现为 door 地址。
- 接口 MTU 使用进程内状态；需要检查多个 TUN interface、fork/exec、fd handoff 时状态一致性。
- 配置消息有 best-effort 路径，部分配置失败不会让 framework ioctl 失败。

因此它是一个有限协议兼容层，不等同于完整 VPN/TUN 设备语义或完整内核网络栈。需要进一步审计 `tunproto.h`、`native/tund/stack.c`、hub 的认证/peer credentials、packet 长度边界、消息版本、重连和资源配额。

## 8. 对 ZeroDroid 的可迁移价值与禁止误用项

| 技术点 | 可借鉴内容 | 不可直接照搬的部分 |
|---|---|---|
| syscall mediation | syscall 分类、拦截策略、兼容层测试方法 | 在同一 Host kernel 上做进程级拦截不能替代 VM boundary |
| rootfs path translation | Guest path 规范化、目录映射、设备节点策略 | 纯字符串拼接不能作为安全的 rootfs containment |
| kernel feature probes | 运行时 capability probe、缓存与 fallback 分类 | probe 结果不能脱离 seccomp/LSM/app policy 作用域 |
| user-space mount table | 为无内核环境提供旧固件兼容 | 不能宣称为真实 Guest mount namespace |
| TUN socket bridge | 用户态 packet transport、VPN 兼容研究 | 不能宣称完整 TUN、完整网络栈或硬件虚拟设备 |
| SELinux daemon | policy RPC、任务注册、状态监测 | 不能只凭 mode/status 就宣称 enforcing 完整 |

ZeroDroid 的生产架构仍应以真实 Hypervisor/Guest Kernel 为边界；上述实现仅作为兼容性研究材料，不能把 AEmulator/AEmulator Plus 的 native runner 或 QEMU linux-user 变成生产 VM backend。

## 9. 后续审计任务（按优先级）

1. **P0：路径 containment** — 逐个追踪所有 path-taking syscall 到 SIGSYS handler，制作 symlink/dirfd/procfd 测试集，验证 rootfs escape。
2. **P0：seccomp filter 覆盖** — 读取 `install_filter()` 与 SIGSYS dispatcher，建立 syscall allow/trap/deny/continue 完整矩阵；确认 IMAGE_BASE 直通区的边界和可伪造性。
3. **P0：SELinux fail-closed** — 完成 `selinux64.h`、daemon、32-bit registration、exec/script paths 的 RPC 和错误路径审计。
4. **P1：vmount** — 完整逐函数审计 mount table、alias、tmpfs、device node 和路径重写。
5. **P1：kernel feature probes** — 测试 seccomp errno、cache reuse、probe table overflow、并发及进程生命周期。
6. **P1：TUN protocol** — 审计 `tunproto.h`、`tund`，加入 fuzz、资源上限、fd ownership 和 disconnect 测试。
7. **P2：跨 API 对照** — 比较 `native/guest64/{21..37}/run64.c` 的补丁差异，确认安全修复是否同步进入所有版本。
8. **P2：来源追溯** — 对照 AEmulator-Plus → AEmulator-Sunset → AEmulator 的固定提交，按 blob SHA、Git history、相似度和许可证分别归类自研、fork、AOSP 移植及 firmware reverse-engineering。

## 10. 审计结论

目前可确认 AEmulator Plus 的 ARM64 runner 已经不是简单的 LD_PRELOAD shim：它具备独立的无 libc runner、seccomp/SIGSYS syscall mediation、Guest rootfs 路径重写、有限 kernel feature stand-ins、用户态 mount table、SELinux daemon state 和 TUN socket bridge。但这些功能仍运行在宿主 Linux kernel 之上。

**当前不能给出的结论：** 不能认定路径隔离已安全；不能认定 SELinux enforcing 完整；不能认定 mount/TUN 语义完整；不能认定 21–37 所有 API 版本实现一致；不能认定该执行模型可作为 ZeroDroid 的生产虚拟机后端。
