# AEmulator Plus Guest64 系统调用中介层审计补充

> 对象：`native/guest64/37/run64.c`  
> 固定上游提交：`98576099b268ccd6fc6c4cce848b77b8e6c71da6`  
> 本文依据已读取的 `trap2_base()`、`do_exec()`、路径 syscall handlers 和设备 syscall handlers。尚未完成 `install_filter()` 全量 BPF 指令级审计，因此不将本文件称为完整 syscall allowlist 审计。

## 1. 发现：多个 namespace / mount 操作被直接伪成功

`trap2_base()` 对以下 syscall 直接返回 0：

- `mount`
- `umount2`
- `chroot`
- `setgroups`
- `unshare`
- `setns`

这不是调用宿主内核完成操作，也不是创建 Guest kernel namespace，而是向 Guest 返回成功。mount 行为另有 `vmount.h` 用户态表模拟，但这不能覆盖 mount syscall 的全部语义；`chroot`、`unshare`、`setns` 和 `setgroups` 在该分支中更是没有执行对应内核状态变更。

**影响：**
- Guest 程序可能误以为已创建 mount/PID/network/user namespace，实际仍处于宿主进程的 namespace。
- Guest 认为已完成 chroot，不能证明 Host VFS 的路径访问被限制在该 root。
- Guest 认为已配置 supplementary groups，但该分支没有更新内核 groups，也未见在这里维护 Guest groups 列表。
- Guest mount table、`/proc/mounts`、statfs 与实际 Host mount state 可能不一致。

**ZeroDroid 结论：** 这组 syscall 的成功返回不能被用作安全隔离证据。若迁移兼容设计，必须把“Guest-visible emulation state”与“Host kernel state”分别记录，并且对 namespace 操作要么实现一致的用户态语义，要么明确返回不支持，不能让上层误判已隔离。

## 2. 发现：Guest seccomp 安装可能被伪成功

`trap2_base()` 对 `seccomp` 的处理是：当 operation 参数 `a[0] <= 1` 时直接返回 0，否则才转发到宿主 syscall。按 Linux seccomp operation 定义，`SECCOMP_SET_MODE_STRICT=0` 与 `SECCOMP_SET_MODE_FILTER=1` 都落入这个分支。

因此，Guest 侧请求安装 strict/filter seccomp mode 时，Runner 可能只返回成功而没有安装 Guest 请求的 filter。需要结合 `install_filter()` 的 BPF 规则、syscall ABI 与调用路径继续确认哪些请求实际会被拦截到该分支，但该代码本身已足以证明这里存在“返回成功但不执行安装”的兼容策略。

**高风险语义：** Android 应用进程（尤其 zygote 派生进程、Chromium/WebView renderer 等）若认为自己的 seccomp sandbox 已启用，实际 Guest filter 可能并未生效。宿主 Android app 自身的 seccomp policy 仍然存在，但它不等于 Guest 预期的 per-process sandbox policy。

必须分别验证：
1. Guest zygote 请求安装 filter 后，子进程实际继承了什么；
2. renderer / isolated process / app sandbox 的 syscall filter 是否真的生效；
3. `seccomp()` 返回值是否与 `/proc/self/status` 中 Seccomp 字段一致；
4. 进程是否能通过 `prctl(PR_SET_SECCOMP)` 进入另一条伪成功路径；
5. 任何 Guest syscall filter 未生效是否被产品安全说明明确披露。

## 3. 发现：capability 和权限操作被模拟为 Guest 身份状态

已读取代码包含以下实现：
- `capget` 将 capability effective/permitted 位图返回为全 1；
- `capset` 交给 `idp_capset()` 更新模拟身份逻辑；
- `getuid/geteuid/getgid/getegid` 返回 Runner 内部 Guest UID/GID；
- setuid/setgid/setresuid/setresgid 等通过 `idp_ok3()` 做用户态校验并更新全局 Guest 身份字段；
- `setfsuid/setfsgid` 直接返回模拟 UID/GID；
- `getgroups` 返回 0（空 supplementary groups）。

这套逻辑是 Guest credential compatibility model，不是 Host kernel credential namespace。尤其 `capget` 全 1 的返回值只代表 Guest 视图，不代表 Host 进程真的拥有这些 capabilities。

需要继续核对：
- 每个 Guest UID/GID 转换是否同步影响文件权限检查、Binder peer identity、Unix socket ownership、TUN exempt list 和 SELinux daemon task identity；
- `capget` 与 `capset` 是否在所有版本保持一致；
- capability 伪造是否会让 Guest 组件跳过安全检查；
- supplementary groups 的空列表是否破坏 Android 文件权限和服务访问控制；
- Host 内核拒绝操作时，Guest-visible errno 是否准确。

## 4. 发现：BPF/eBPF 采用空对象和零值兼容，不是真正 eBPF datapath

读取的 `bpf()` handler 对一部分命令返回 memfd/`/dev/null` 作为对象替代，map lookup 返回零值，delete/next-key 等返回 ENOENT；ring buffer 由固定大小 memfd stand-in，epoll/poll 被改写成等待但不会产生真实事件的 eventfd 机制。

源码注释明确指出：
- netd 的 eBPF maps 被 empty objects stand in；
- lookup/walk 不产生真实统计数据；
- ring buffer 不会有 producer 写入；
- 某些 program attach/query 返回合成结果。

这可让依赖 eBPF API 的框架组件通过初始化检查，但不能提供真实的流量统计、网络策略、过滤、UID accounting 或 BPF program execution。对于网络行为，不能把“netd 初始化成功”误认为真实 Android netd/eBPF 功能已运行。

## 5. 发现：reboot 被转换成退出，调度/锁页等部分操作被弱化

已读代码还包含：
- `reboot` 直接退出当前 Guest 进程；
- 某些 `sched_setscheduler` 的 EPERM 被转换为成功；
- 对特定 mlock/mlockall 类 syscall 的 ENOMEM/EPERM 返回成功；
- 对 RLIMIT_MEMLOCK 的特定修改失败返回成功；
- `prctl` handler 对过滤器允许到达的操作直接返回 0。

这些是为旧固件启动而做的兼容折衷，不是 Host 内核已执行相应管理动作。需要在功能清单中标为 no-op / best-effort / synthetic success，不能标记为完整支持。

## 6. 发现：部分 Guest BPF / netlink / firewall 命令被吞掉

`run64.c` 的启动逻辑对 `ip`、`tc`、`iptables`、`ip6tables`、restore 工具和 `ndppd` 等命令存在直接退出成功的路径；iptables-restore 还会针对 `#PING` 行回显以满足 netd 的握手逻辑。结合 netlink socketpair stand-in 和 BPF 空对象，这表明部分网络管理命令只满足 Guest 框架的控制流要求，不会配置手机 Host 的真实路由、防火墙或 netfilter。

这也意味着必须区分：
- Guest 内部看到的“命令成功”；
- Guest 用户态网络栈实际实现的功能；
- Host kernel 的真实路由、防火墙和 netfilter 状态；
- `native/tund` 通过用户态 socket bridge 实际承载的 packet path。

## 7. 后续必须补齐的验证

| 优先级 | 项目 | 验证内容 |
|---|---|---|
| P0 | seccomp | 读取 `install_filter()`，导出完整 BPF syscall action matrix；验证 Guest filter 是否被忽略 |
| P0 | namespace | 记录调用前后 `/proc/self/ns/*` inode，验证 unshare/setns 是否实际改变 namespace |
| P0 | chroot | 在隔离测试目录中验证 chroot 后绝对路径、相对路径、proc fd 和 symlink 访问 |
| P1 | credentials | 对照 Guest UID/GID/capability 与实际 Host `getresuid/getgroups/capget` |
| P1 | BPF | 确认所有 synthetic success API 的调用者和对功能的实际依赖 |
| P1 | firewall | 证明 iptables-restore 回显并没有在 Host 创建规则；验证 Guest 网络路径是否仍可绕过 tund |
| P1 | error semantics | 为每个 no-op syscall 建立 errno/side-effect 测试，识别“伪成功”对系统安全的影响 |

## 8. 对 ZeroDroid 的直接启示

1. **禁止把进程内 syscall hook 当作 VM 安全边界。** 真正隔离必须由 Hypervisor、Guest Kernel 和受控虚拟设备提供。
2. **禁止对安全相关 syscall 无条件返回成功。** 尤其 seccomp、namespace、chroot、mount、capability 和 credential 操作；应实现可验证语义或明确返回不支持。
3. **将兼容成功与功能成功分离。** 日志、状态页、UI 和 API 必须区分 native、emulated、stub、no-op、unsupported。
4. **把 Guest security posture 做成可审计状态。** 显示真实 namespace、seccomp、SELinux enforcement、capability 和网络隔离状态，而不是读取 Guest 自己报告的伪装值。
5. AEmulator Plus 这部分源码可作为兼容层研究样本，但不应作为 ZeroDroid 生产 VM 后端。

## 9. 结论

这条 Guest64 路径通过大量 syscall interception 和 synthetic success 让 Android 固件在普通宿主进程中继续启动，但它对 mount/namespace/chroot/seccomp/BPF/network administration 等接口存在明确的语义弱化。**Guest 认为某项安全机制已开启，不等于宿主内核真的执行了该机制。**

当前仍未完成 `install_filter()` 的完整 BPF 审计、所有 trap syscall 的穷举，也未在真机上验证实际行为。上述发现是源码层面的审计结果，不是设备动态测试结论。
