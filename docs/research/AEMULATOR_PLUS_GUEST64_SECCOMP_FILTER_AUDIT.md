# AEmulator Plus Guest64 Seccomp BPF Filter 审计

> 审计对象：`native/guest64/37/run64.c` 中的 `install_filter()`、`trap2_base()` 与 SIGSYS dispatch。  
> 固定上游提交：`98576099b268ccd6fc6c4cce848b77b8e6c71da6`。  
> 状态：已读取完整 `install_filter()` 实现并静态分析 BPF 跳转逻辑；尚未在设备上构造绕过 PoC，故“IP-window 绕过”标记为高优先级潜在缺陷，等待动态确认。

## 1. Filter 的真实工作方式

`install_filter()` 构造 classic BPF seccomp program，执行顺序如下：

1. 检查 syscall architecture 是否为 `0xC00000B7`（AArch64）；不匹配直接 ALLOW。
2. 读取 `seccomp_data.instruction_pointer` 的高 32 位，与 `IMAGE_HI=0x20` 比较。
3. 高位匹配时读取 instruction pointer 低 32 位；低位小于 `IMAGE_SPAN=0x00400000` 的 syscall 直接 ALLOW。
4. 其余 syscall 进入 syscall-number dispatch：命中 `trapped[]` 和附加的 syscall 列表时返回 TRAP，SIGSYS handler 调用 `trap2_base()`；未命中通常 ALLOW。
5. 对 `mmap`、`madvise`、`prctl`、`rt_sigprocmask`、`clone` 等使用参数条件分支。
6. 若 `g_trace==2`（trace-all），除线程/进程创建、退出、munmap 等必要 syscall 外，额外 trap 其余调用。

Runner 的常量是 `IMAGE_HI=0x20`、`IMAGE_SPAN=4 MiB`，注释明确该范围用于 runner image 与 trampoline。这个机制让 Runner 自身的 syscall 不会递归进入 SIGSYS handler。

## 2. P0：基于 instruction pointer 的 4 MiB allow window 可能被 Guest 利用

### 2.1 静态代码事实

BPF 规则允许所有从下列指令地址范围发起的 syscall：

```
0x2000000000 <= instruction_pointer < 0x2000400000
```

这不是对具体 Runner 函数地址的 allowlist，而是一个连续的 4 MiB 区间。与此同时：

- Guest 与 Runner 在同一个 Host process/address space 中运行。
- Guest 的 `mmap` 会进入 SIGSYS handler；普通映射最终仍调用 Host `mmap`。
- `mprotect` 没有出现在该 filter 的 trap 列表中，通常直接由 Host kernel 执行。
- `tramp_init()` 只在 `_end` 后面寻找一个 64 KiB trampoline slot；从当前已读代码看，没有看到把整个 4 MiB window 的剩余部分永久 PROT_NONE 保留或通过固定映射覆盖的机制。

### 2.2 潜在绕过路径

如果 Guest 能在该 4 MiB allow window 内找到未映射页，就可能通过被 trap 的 `mmap` 在该地址建立可执行映射，再执行该页中的 Guest-controlled code。该代码发起的 syscall instruction pointer 落在 BPF 的 allow window 内，因而可能绕过 syscall-number trap dispatch。

这会影响的不只是路径重写，还可能绕过 Runner 对 Binder、身份模拟、SELinux mediation、网络捕获和 Host path translation 的用户态中介。

**当前结论：** 这是由静态 filter 结构直接推导出的 P0 潜在 filter bypass。尚未证明目标设备上可稳定获得可执行空洞，也未执行攻击 PoC；因此不把它标记为已利用漏洞，但在完成验证前不能将该 filter 视为可靠的 Guest syscall security boundary。

### 2.3 必须完成的验证

1. 从 Guest 代码读取 `IMAGE_BASE` 附近映射，确认 4 MiB window 内实际占用范围。
2. 枚举剩余未映射页，确认能否用 `MAP_FIXED_NOREPLACE` 或普通 mmap 取得。
3. 在候选页映射 Guest-controlled code，切换为可执行并从该页执行 syscall。
4. 用 `/dev/.aemu-trace-all` 对照：正常 Guest syscall 应触发 trace；候选窗口内的 syscall 是否绕过 trace。
5. 以受控测试 syscall 验证是否能绕过路径映射，例如对 Guest 绝对路径与 Host 临时路径进行差异测试；不得对真实用户数据做越权测试。
6. 在所有 API 版本 21–37 重复验证，不能只测 API 37。

## 3. 修复建议

优先级从高到低：

1. **不要用连续 IP range 作为 Runner 信任边界。** 最稳妥方案是消除“Guest 与 Runner 同地址空间”的架构依赖，使用独立进程/真正 Guest Kernel boundary。
2. 若短期必须保留该架构，至少在 Runner 启动时把整个 4 MiB 区域以不可访问映射完整 reserve，并确保 Guest 不能通过 `MAP_FIXED` 替换；但必须考虑 Runner 自身、trampoline、ASLR、ELF loader、线程栈和 exec 生命周期，不能只 reserve 后就宣称安全。
3. 将 Runner 可信代码和 trampoline 放入独立、不可被 Guest 覆盖的受保护映射；对所有可执行映射实施 W^X 和地址范围限制。
4. 对 Guest `mmap/mprotect/pkey_mprotect/remap_file_pages` 等内存管理 syscall 做统一策略，避免 Guest 通过地址布局改变 filter 判定结果。
5. 为每个 release 自动生成 filter disassembly、IP boundary test 和 negative tests；把它们作为构建门禁。

即使完成上述修复，Host Android app 的 seccomp、SELinux 和权限仍是最后一道宿主边界，不能将用户态 syscall filter 等同于 Hypervisor isolation。

## 4. 其他 filter 行为

### 4.1 未命中列表的 syscall 默认 ALLOW

`install_filter()` 在 syscall-number dispatch 末尾将未命中普通 trap 列表的 syscall 跳转到 ALLOW。只有 trace-all 模式才对“其余 syscall”额外 trap。必须持续维护 syscall matrix，不能假设未知 syscall 默认拒绝。

### 4.2 PRCTL 参数过滤

filter 对 `prctl` 的 option 参数单独分支，重点 trap `PR_CAPBSET_DROP`、`PR_SET_SECCOMP`、`PR_SET_KEEPCAPS` 和 `PR_CAP_AMBIENT`。实际语义还需要结合 `trap2()` wrapper 与 `trap2_base()` 的处理一起确认，不能仅根据 BPF action 推断每个 option 的最终返回值。

### 4.3 mmap 参数过滤

常规 `mmap` 在部分情况下被允许直通；只读 file mapping 和缺少 `F_SEAL_FUTURE_WRITE` 时的 writable shared mapping 会走 trap。该分支与 ashmem stand-in 有关。必须把 mmap 地址、protection、flags、fd 类型和 Guest IP 组合测试，而不能只验证单一 PROT_READ/PROT_WRITE case。

### 4.4 syscall architecture mismatch

架构检查失败时 filter 直接 ALLOW。虽然该 runner 目标是 AArch64，但应在所有构建产物上验证 ABI、compat task 和 translator 运行时不会意外以不同 seccomp arch 进入该分支。

## 5. 关于 Guest seccomp 安装语义的修正说明

`trap2_base()` 对 `seccomp` syscall 的处理为：operation 参数 `a[0] <= 1` 时返回 0，否则转发。这里可确认 syscall 级 `SECCOMP_SET_MODE_STRICT` / `SECCOMP_SET_MODE_FILTER` 请求存在 synthetic success 路径。

`install_filter()` 自己在初始化阶段通过 `prctl(PR_SET_NO_NEW_PRIVS)` 和 `prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, ...)` 安装 Runner filter。Guest 后续通过 `prctl(PR_SET_SECCOMP)` 的行为，需要结合 `trap2()` wrapper 完整确认；本报告不把 syscall 级 `seccomp()` 的发现扩大成对所有 prctl 变体都已确认的结论。

## 6. 结论

当前 filter 具备明确的 syscall trap dispatch，但其核心信任判断包含一个覆盖 4 MiB 的 instruction-pointer allow window。由于 Guest 和 Runner 共用地址空间、Guest mmap 仍能进入 Host mmap handler、mprotect 通常未被 trap，必须优先验证该 window 是否能被 Guest-controlled executable mapping 占用。

**在 IP-window PoC、全版本 filter matrix 和宿主 app seccomp 组合测试完成前，不应将 AEmulator Plus Guest64 的 seccomp 机制描述为已经建立可靠的 Guest syscall isolation。**


## 7. Build script cross-check：未见预留整个 allow window

进一步读取上游 `native/guest64/build.sh`（blob SHA `5bacf86a03ca3ebc09764ab52d405c92031d79ca`）：

- Runner 以 `-static -nostdlib -ffreestanding -fno-pic -no-pie` 编译；
- 链接地址固定为 `--image-base=0x2000000000`；
- 脚本没有对 `[IMAGE_BASE, IMAGE_BASE + IMAGE_SPAN)` 做完整 reserve；
- `run64.c` 的 `tramp_init()` 只寻找并映射一个 64 KiB slot，而不是保留整个 4 MiB 区间。

这进一步支持“4 MiB allow window 中可能存在可映射空洞”的静态推断。但仍需读取最终 ELF 的 PT_LOAD/LOAD segment、BSS 实际终点，并在真实运行进程中枚举映射，才能确认空洞的精确位置与可利用性。

**审计状态更新：** IP-window 问题从“仅由 BPF 规则推导”提升为“BPF 规则 + build script 均未显示完整窗口保留”的高优先级潜在缺陷；仍未完成运行时 PoC，不标记为已利用。
