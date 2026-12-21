# Guest Process and Thread Runtime Audit

## 1. Scope, source revision and evidence boundary

This document audits the process/thread behavior visible in the current ZeroVMDroid `main` branch:

| Source | Blob SHA | Scope |
|---|---|---|
| `third_party/upstream/AEmulator-Plus-main/native/guest64/37/run64.c` | `e2863bdf4228ffdeaaabe5759897d7445629cc79` | ARM64 runner, syscall filter, clone dispatch, SIGSYS and exec path |
| `third_party/upstream/AEmulator-Plus-main/native/guest64/kfeat.h` | `999babd6e5e427c781e507172237a4d97c95dfea` | Kernel feature probes, clone3 fallback, fork and MADV_WIPEONFORK stand-in |
| `third_party/upstream/AEmulator-main/native/guest64/37/run64.c` | `e63099d39681ccfa52cd8e1d26eed2f097abc6c2` | Baseline comparison |

Line references refer to these blobs. The review is source-only: no native build, Android device execution, syscall trace, stress test, or kernel differential test was performed. It must not be read as proof of Android 8–18 compatibility or security.

## 2. Executive findings

1. **Ordinary Guest clone/thread creation is predominantly Host-kernel behavior.** The Plus runner does not implement a general userspace scheduler or a complete Guest process table. The `clone` syscall is trapped only for the specific older-kernel `MADV_WIPEONFORK` compatibility case; trace-all mode also has a special allow rule for clone/clone3 because replaying thread creation inside SIGSYS would be unsafe.
2. **The custom clone handler is narrow.** `kf_fork()` accepts fork-style calls with no child stack and no `CLONE_VM`; it delegates to Host `clone`, then zeroes registered pages in the child. It does not create a new thread, emulate a general clone flag set, or virtualize PID/TID.
3. **clone3 fallback is intentionally limited.** On a kernel/policy where clone3 probes as ENOSYS, a restricted fork-shaped clone3 request is translated to clone. New-stack/thread requests and features such as pidfd, set_tid, cgroup and clear-sighand are rejected with ENOSYS.
4. **TLS, futex, clear-tid and robust-list are not separately emulated in this runner.** No matching syscall cases or explicit symbols for `futex`, `set_tid_address`, or `set_robust_list` appear in the audited runner/kfeat sources. They therefore remain Host-kernel operations unless another outer layer or translator changes them.
5. **Guest task identity is not independently virtualized.** Native getpid/gettid, wait and process lifecycle calls are not represented by a full Guest PID/TID namespace in this code. Guest-visible proc path rewriting does not create a kernel PID namespace.
6. **Signal delivery uses Host signal machinery with SIGSYS mediation.** The runner installs a process signal handler, uses an alternate/private handler stack for trapped syscalls, and adjusts selected signal actions/masks. It does not replace the Host kernel's signal scheduler.
7. **The process replacement path is a runner re-exec.** Guest execve/execveat is intercepted and translated by `do_exec()`, which executes the runner again with a reconstructed environment. The filter is intended to survive this image replacement; the `AEMU64_F` marker prevents a second filter installation.

The architecture is therefore a native Host process runtime with compatibility hooks, not an independent Guest kernel process subsystem.

## 3. clone and fork behavior

### 3.1 Normal clone path

Plus `run64.c` has the following explicit dispatch cases around lines 1862–1863:

- syscall 220 (`clone`) → `kf_fork(a[0], a[1], a[2], a[3], a[4])`;
- syscall 435 (`clone3`) → `kf_clone3((const void *)a[0], (u64)a[1])`.

These cases are reached only when the seccomp filter traps the relevant syscall. The filter around lines 3158–3170 adds the clone trap only if the feature probe reports missing `MADV_WIPEONFORK`; clone3 is trapped only if the clone3 probe reports it missing. Otherwise these calls are allowed through to the Host kernel.

When the feature is present, native clone/clone3 semantics are therefore supplied by the Host kernel. When feature emulation is active, only the restricted cases described below are intercepted.

### 3.2 kf_fork() compatibility stand-in

Source: `native/guest64/kfeat.h`, approximately lines 300–370.

The stand-in exists to reproduce `MADV_WIPEONFORK` on older kernels:

- `kf_madvise_wipe()` records ranges requested with advice 18 (`MADV_WIPEONFORK`) and removes ranges requested with advice 19 (`MADV_KEEPONFORK`).
- The range table is fixed at 64 entries.
- `kf_fork(flags, stack, ptid, tls, ctid)` rejects a non-zero child stack with `-EINVAL`.
- It calls the Host clone syscall with `flags, 0, ptid, tls, ctid, 0`.
- In the child return path (clone returns zero), it invokes `kf_wipe_child()` to clear the registered pages.
- `kf_fork_standin(flags)` identifies only calls without `CLONE_VM`; clone with `CLONE_VM` is allowed through, covering normal threads, vfork-like and posix_spawn-style calls.

The code's comment explicitly describes this as a fork-style clone where the child resumes through the same handler frames. It is not a general child bootstrap or thread-start trampoline.

**Important implications:**

- Fork semantics are Host-kernel fork semantics plus a userspace post-clone memory wipe.
- The child inherits the Host process image, open FDs, mappings and other kernel state according to the actual clone flags and Host kernel rules.
- The child shares the parent's address space only if the caller asks for `CLONE_VM`; those calls are intentionally not handled by this stand-in.
- No Guest PID allocation, PID translation table or wait-status translation is implemented here.
- The zeroing table is process-global. A fork child sees the copied table and clears mapped pages, but there is no per-Guest-task ownership model.
- The code uses 4 KiB page rounding and fixed table capacity. This requires review on 16 KiB page-size devices and when the table is full.
- The source comment acknowledges an address-reuse edge case: a range unmapped and remapped at the same address before fork may be cleared even if it is no longer the original allocation.

### 3.3 MADV_WIPEONFORK range management risks

The implementation checks alignment and arithmetic overflow and calls `mincore()` before clearing each page in the child. However:

- `g_kf_wipe` and `g_kf_wipe_n` are process-global mutable state with no visible lock or atomic protocol.
- `kf_wipe_sub()` can split an interval; if the table is full, the second interval in a split is not recorded, potentially losing the exact range semantics.
- The fixed 4 KiB rounding is not a portable substitute for querying the actual page size.
- `kf_wipe_child()` performs a page-by-page mincore and memset loop after clone. It can be expensive for large ranges.
- A child created while another thread modifies the range table can observe a fork-time snapshot that races with the mutation. Host fork's address-space snapshot does not automatically make application-level table mutation race-free.

ZeroDroid should prefer native kernel support where it is reliable. Any stand-in must be thread-safe, page-size aware, bounded with explicit failure behavior, and tested against unmap/remap/fork races.

## 4. clone3 behavior

Source: `kfeat.h`, approximately lines 375–410; filter and dispatch in `run64.c` lines 1863 and 3170.

The feature probe calls clone3 with a null argument. An ENOSYS result means the feature is treated as missing. On that path `kf_clone3()`:

1. Returns EFAULT for a null pointer.
2. Returns EINVAL if `size < sizeof(struct kf_clone_args)` (64 bytes).
3. Returns E2BIG if `size > 4096`.
4. Checks extension bytes after the known structure and returns ENOSYS if any are non-zero.
5. Rejects invalid exit-signal/low flag combinations with EINVAL.
6. Rejects high flag bits, CLONE_VM, CLONE_PIDFD, non-zero child stack or stack size with ENOSYS.
7. Converts the remaining fork-shaped request to `kf_fork(flags | exit_signal, 0, parent_tid, tls, child_tid)`.

This is a compatibility shim for a narrow fork case, not a clone3 implementation. In particular it does not support:

- clone3 thread creation with a child stack and CLONE_VM;
- pidfd creation;
- set_tid / set_tid_size;
- cgroup placement;
- CLONE_CLEAR_SIGHAND;
- arbitrary future clone_args extensions.

The structure definition in this version contains the initial eight 64-bit fields through `tls`; later kernel ABI fields are handled only by the extension-byte check. The implementation must be kept synchronized with the exact clone3 UAPI size/version rules rather than assuming a permanently fixed 64-byte structure.

## 5. Thread creation, TLS and task state

### 5.1 Thread creation

There is no general Guest thread creation subsystem in the audited runner. Native Guest calls that use clone with `CLONE_VM` pass to the Host kernel. That means:

- Host kernel creates and schedules the actual thread.
- Guest threads are Host threads in the same process, not independently scheduled Guest tasks.
- Host limits, cgroup accounting, app process limits and Android runtime restrictions apply.
- Thread stacks and guard pages are supplied by the Guest/Bionic caller and Host VM mapping behavior.
- Host TIDs are used by kernel interfaces unless another layer rewrites the result.

The runner's SIGSYS stack pool is a per-trapped-call resource, not a Guest thread pool. It allocates a 128 KiB handler stack per active slot, with a 1,024-slot global pool. This is separate from the Guest thread's own stack.

### 5.2 TLS

The runner has no explicit `CLONE_SETTLS` branch or custom TLS allocator in the audited source. For native ARM64 clone calls that reach the Host kernel, the TLS argument is passed according to the AArch64 clone syscall ABI. In the restricted clone3 fallback, the `tls` field is forwarded into the clone syscall.

The Guest's thread pointer is expected to be managed by Guest Bionic/Guest code, while the Host kernel's thread creation path installs the requested thread pointer. This is a delicate boundary: the runner's opening comment states that the Guest owns the thread pointer and that the runner uses no libc. ZeroDroid must verify the exact AArch64 register/argument ABI and the entry trampoline for each supported runner build. Do not infer that this establishes separate Host and Guest TLS namespaces; both are one native thread context.

### 5.3 Futex

No explicit futex syscall number/case or futex translation helper appears in the audited Plus `run64.c` or `kfeat.h`. Futex calls therefore remain Host-kernel futex operations under the Guest's native virtual addresses and Host process address space.

Consequences:

- Private/shared futex semantics are Host kernel semantics.
- PI futex operations, robust owner-death handling and timeout behavior depend on Host kernel support.
- Guest memory layout and synchronization objects must be valid in the Host process.
- A process-wide userspace lock table or per-Guest futex namespace is not present in this code.
- Cross-process shared futex behavior depends on the backing mapping and Host kernel rules, not on a Guest kernel abstraction.

### 5.4 clear_tid and robust_list

No explicit `set_tid_address` or `set_robust_list` handling is present in the audited files. When the Guest issues these syscalls, the normal path is Host-kernel handling (subject to the process seccomp policy). Thus:

- `CLONE_CHILD_CLEARTID` / clear-child-tid behavior is owned by the Host kernel.
- The kernel's exit-time clear and futex wake operate on the actual Host process mapping.
- Robust-list registration and owner-death processing are Host-kernel behavior.
- The Guest cannot assume a separately virtualized Guest TID or robust-list address space.

These operations must be verified with Bionic and ART versions that use them. The lack of a custom handler is not itself proof that all Host kernels supported by the project implement the required semantics.

## 6. Process IDs, wait and exit

The runner's diagnostic code directly calls Host getpid/gettid to identify trace records. The audited syscall filter does not include getpid/gettid in its normal trapped set. The process runtime does not expose a complete Guest PID/TID namespace.

The kernel-feature header uses raw Host `clone` and `wait4` in its feature probes. The child status is read directly from the Host wait status. There is no general Guest PID remapping layer demonstrated by these paths.

AEmulator's virtual proc path rewriting may make selected process paths appear Guest-relative, but that is not equivalent to a PID namespace. A Guest service that compares PID values, opens `/proc/<pid>`, uses pidfds, waits for children, or relies on namespace-specific process relationships can expose mismatches.

The `reboot` syscall path in the syscall audit exits the Host process group; it does not restart an independent Guest kernel. Likewise, Guest process exit ultimately uses Host `exit`/`exit_group` semantics.

## 7. Signal behavior and inheritance

### 7.1 Handler installation

The Plus runner installs SIGSYS with `SA_SIGINFO | SA_NODEFER | SA_ONSTACK` before installing seccomp. It explicitly unblocks SIGSYS. Selected fatal signals are routed through `fatal_relay`. The handler dispatches using the Host signal ucontext and writes the emulated syscall result back into the saved register context.

The private stack mechanism is in `run64.c` approximately lines 3019–3092:

- Fixed pool of 1,024 handler slots.
- Each stack is 128 KiB with a 4 KiB guard page.
- A slot is claimed using atomic compare/exchange.
- The thread's alternate signal stack is temporarily redirected to the private stack to permit nested signals.
- The previous alternate stack is restored and the slot released after dispatch.
- If the pool cannot supply a slot, handler work falls back to the original signal stack.

This stack pool does not implement Guest thread lifecycle or signal queueing. It only protects the SIGSYS dispatch stack.

### 7.2 Signal action and mask mediation

The syscall switch intercepts Guest `rt_sigaction` and `rt_sigprocmask` to protect SIGSYS and maintain the runner's dispatch invariants. Selected Guest signal handlers are relayed; SIGSYS cannot be replaced by Guest code. The exact mask transformations and signal-frame offsets are documented in the Seccomp/SIGSYS audit.

Other signal delivery, pending queues, thread-directed delivery, stop/continue state and kernel scheduling remain Host kernel behavior. The runner must preserve Bionic's expectations while not allowing Guest code to disable the syscall interception mechanism.

### 7.3 Inheritance caveats

- Signal dispositions and masks follow Host clone/fork/exec semantics, modified by the runner's SIGSYS/fatal-signal wrappers.
- Linux alternate signal stack is not inherited by a newly created thread in the same way as process-wide signal dispositions; each Guest thread may need its own alternate stack or the handler fallback path.
- Fork inherits process memory including runner global tables and stack-pool state. A fork child created while other threads are inside the handler may inherit busy-slot flags and stale alternate-stack bookkeeping.
- Exec resets caught signal dispositions under normal Linux semantics. The runner re-exec path reinstalls its own handler before Guest execution; the seccomp filter inheritance and environment marker are covered in the next exec lifecycle audit.
- Signal delivery during private-stack swap, thread exit and fork needs stress testing; source inspection alone cannot establish race freedom.

## 8. Seccomp inheritance and trace-all exceptions

The filter is installed after SIGSYS setup. The normal filter allows clone/clone3 unless a specific compatibility condition requires trapping. In trace-all mode the filter still allows clone, clone3, rt_sigreturn, exit and exit_group, because the comments explain that a newly created process/thread starts on its own stack and that a thread which exits has already unmapped its stack. This is an explicit design constraint: those syscalls cannot be safely replayed as ordinary nested trapped operations.

Seccomp filters are inherited by child tasks according to Host kernel rules. The source does not install a TSYNC filter for an arbitrary pre-existing thread set; startup ordering and child inheritance are therefore part of the execution model. This audit does not establish behavior for every unusual clone flag combination or externally created thread.

## 9. Risks and ZeroDroid design decisions

| ID | Risk | Evidence | Required ZeroDroid decision |
|---|---|---|---|
| PROC-THR-01 | Host PID/TID exposure | getpid/gettid and wait paths are not generally virtualized | Define whether Guest sees Host IDs, synthetic IDs, or a full task namespace; do not mix these models |
| PROC-THR-02 | clone flag coverage | only narrow fork-style fallback is custom; normal calls pass through | Maintain a versioned clone/clone3 ABI matrix and validate all flags used by Bionic/ART |
| PROC-THR-03 | TLS ABI boundary | TLS forwarded to Host clone, no separate TLS runtime | Verify AArch64 clone ABI, child entry, thread pointer and signal-handler reentrancy |
| PROC-THR-04 | futex compatibility | no custom futex layer | Test private/shared/PI/robust futex behavior on every supported Host kernel family |
| PROC-THR-05 | clear-tid/robust-list | delegated to Host kernel | Test child TID clear/wake and robust owner-death with thread/process exit |
| PROC-THR-06 | wipe-on-fork table races | global fixed 64-entry range table, no visible lock | Replace with synchronized interval registry and page-size-aware logic or require native kernel support |
| PROC-THR-07 | clone3 partial implementation | only fork-shaped subset translated | Return exact documented errors; reject unsupported flags consistently; keep UAPI structure versioned |
| PROC-THR-08 | fork of active runner state | global FD, Binder, SELinux, signal-stack and lock tables | Define fork safety or prohibit unsupported fork patterns; audit every subsystem's at-fork behavior |
| PROC-THR-09 | signal alt-stack state | per-thread alternate stacks plus shared handler pool | Test threads without alt stack, nested signals, slot exhaustion, thread exit and fork races |
| PROC-THR-10 | seccomp inheritance | Host semantics, no TSYNC path shown | Install before Guest threads; prove every task is filtered and prevent unfiltered task creation |
| PROC-THR-11 | Android app limits | real Host threads/processes consume app resources | Surface thread/process exhaustion and background restrictions as explicit runtime states |

### Recommended ZeroDroid process model

For the first native ARM64 engine, use Host threads and Host kernel scheduling only where the syscall ABI and sandbox policy have been validated. Maintain a userspace task registry for Guest-visible metadata and lifecycle diagnostics, but do not claim that registry is a kernel PID namespace. If independent Guest PID, namespace, robust futex, or process isolation is a hard requirement, it requires a substantially stronger execution architecture than the AEmulator runner model.

## 10. Required validation gates

| Gate | Test evidence required |
|---|---|
| THR-01 | clone thread creation with CLONE_VM/FILES/SIGHAND/THREAD/SETTLS |
| THR-02 | clone fork-style flags, parent_tid/child_tid and exit signal |
| THR-03 | clone3 64-byte and extended-size ABI, invalid pointers, invalid flags and unsupported extension bytes |
| THR-04 | TLS value observed correctly in child before and after Guest Bionic startup |
| THR-05 | futex wait/wake, timeout, EINTR, PI operations and shared mapping behavior |
| THR-06 | set_tid_address clear and wake on normal exit, cancellation and signal death |
| THR-07 | robust-list owner death and malformed list handling |
| THR-08 | per-thread signal masks, dispositions, alternate stacks and nested SIGSYS |
| THR-09 | fork while other threads are in Binder, SIGSYS, FD registry and SELinux paths |
| THR-10 | seccomp coverage on every created thread and child process |
| THR-11 | process wait/exit status, PID/TID and procfs consistency |
| THR-12 | Android 8–18 official GSI runtime workloads on real devices, including zygote and ART |

No gate is marked passed by this audit.

## 11. Next source-review sequence

1. The execve/execveat, runner re-exec, ELF loader, PT_INTERP, environment, FD inheritance and seccomp persistence review is complete in [12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md](12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md).
2. Locate and audit the actual assembly `enter_guest` implementation and verify the AArch64 entry ABI.
3. Audit `kf_close_range()` and FD ownership/close semantics, including CLOEXEC and unshare flags.
4. Trace Guest dynamic linker and Bionic startup requirements against official Android GSI releases.
5. Convert the findings into ZeroDroid process/runtime contracts and tests before implementation.
