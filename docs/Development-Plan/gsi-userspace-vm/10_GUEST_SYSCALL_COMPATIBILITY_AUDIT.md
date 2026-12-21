# Guest Syscall Compatibility Audit

## 1. Scope, revision and evidence boundary

This audit follows the complete `trap2_base(long nr, long *a, void *uc, char **pbp)` switch in:

- `third_party/upstream/AEmulator-Plus-main/native/guest64/37/run64.c`
- Audited branch: ZeroVMDroid `main`
- Source blob SHA: `e2863bdf4228ffdeaaabe5759897d7445629cc79`
- Function begins at source line 1845 and ends at line 2825 (the following code starts crash-reporting helpers).
- The dispatch is called from the SIGSYS path documented in `09_NATIVE_ARM64_SECCOMP_SIGSYS_AUDIT.md`.

The audit describes source behavior. It does not claim that the code builds, that every branch is reachable under every filter configuration, that Android 8–18 boots, or that the emulation is secure. Runtime behavior also depends on the seccomp trap set, `trap2`/pointer helpers, included compatibility headers, host kernel, SELinux, and the active environment flags.

The baseline AEmulator runner is not exhaustively compared in this document. The Plus-only additions explicitly visible in this revision include kernel-feature fallbacks, TUN/network capture, virtual mounts, SELinux daemon integration, newer Android syscall compatibility and additional virtual device paths.

## 2. Dispatcher contract and common mechanics

The dispatcher receives a raw AArch64 syscall number and six raw arguments from the Guest register context. It returns a raw Linux syscall result: non-negative values are success; negative values represent `-errno`. Examples in this function include `-ENOENT` (-2), `-EACCES` (-13), `-EEXIST` (-17), `-EINVAL` (-22), `-ENOSYS` (-38), and `-EFAULT` (-14).

Important shared helpers and conventions:

- `P(i)` reads a Guest pointer argument through the per-trap pointer buffer abstraction; `PB(i)` provides a scratch buffer. `NEEDX(i)` requires path translation for argument `i`; `X(i)` is used for translated-path access in the xattr path. Their definitions and bounds must be audited together with the caller in `trap2`; this document does not assume that a C pointer dereference is intrinsically safe.
- `xl` / `xl_x` map absolute Guest paths into the image root, apply optional virtual-mount rewriting, special-case selected procfs/sysfs/device paths and shared storage, and leave relative paths relative. The lexical normalizer alone is not a complete containment mechanism.
- `guestfs_open`, `guestfs_write_allowed`, `guestfs_owned_fd`, `guestfs_target_owned`, and `guestfs_visible` enforce the implementation's image/FD ownership policy. Their exact symlink, dirfd, mount and race guarantees are not proven by this switch audit.
- `S0`–`S6` and `sc` issue raw Host syscalls. Consequently, a pass-through is still a Host-kernel operation under the Android app UID, process credentials, SELinux domain and sandbox.
- When no case matches, the function either performs the raw syscall if `g_trace == 2`, or returns `-ENOSYS`. This is not a universal “forward unknown syscalls” policy.

## 3. Syscall behavior inventory

### 3.1 Memory, mapping and kernel feature compatibility

| Guest syscall / number | Source behavior | Guest-visible result and risk |
|---|---|---|
| `madvise` (233) | Uses `kf_madvise_standin` / `kf_madvise_wipe` for a missing `MADV_WIPEONFORK` feature. Otherwise forwards to Host, but clips a range that would cover the active signal frame, preserving a margin below it. | Feature translated or Host operation. The signal-frame address arithmetic and fixed 4 KiB rounding need 16 KiB-page review and overflow checks. |
| `mmap` (222) | Checks kernel feature restrictions with `kf_mmap_check`; routes Binder mappings to `binder_mmap`; for a specific 32-bit property-area mapping may create a private writable copy, modify GLES property flags, then make it read-only; otherwise forwards all six arguments. | Mixed emulation/pass-through. The property special case depends on inode identity and fixed offsets/keys. Validate map length, flags, fd identity and 32-bit-only policy. |
| `memfd_create` (279) | Usually forwards. For translated x86 guests and JIT-cache names, returns `-ENOSYS` so ART takes a single-view JIT fallback. | Selective denial for translator compatibility. This intentionally changes Guest feature detection and needs ART-version tests. |
| `madvise`, `mmap`, `memfd_create` | No general Guest address-space abstraction is visible in this switch; the Host process address space is used. | Guest and Host share one process VM. Mapping collision, W^X, executable mappings and address-space exhaustion are Host-process concerns. |
| `ftruncate` | Used internally for synthetic BPF ring-buffer memfds; not separately handled in the visible switch. | Falls through to `-ENOSYS` unless `g_trace == 2` or another outer dispatch handles it. Internal helpers invoke raw syscall wrappers directly. |

### 3.2 Path, file descriptor and metadata virtualization

| Syscall group | Source behavior | Guest-visible result and risk |
|---|---|---|
| `openat` (56) | Handles `/proc/self/exe`, virtual-mount process exe paths, cgroup control files, absent emulator-only nodes, ashmem, ION, DMA heap, Binder/hwbinder/vndbinder, TUN, synthetic input nodes, proc attr files, trace marker, SELinux files, meminfo, maps, 32-bit proc stat/status and synthetic SELinux status/policy files. Remaining paths go through `NEEDX(1)`, `guestfs_open`, then `se64_dir_check`. | Path-specific redirect, synthetic FD, emulated device, or rooted open. Many branches intentionally return fake files/devices. Verify every synthetic FD's close/dup/fork lifecycle and Guest-visible mode/ownership. |
| `newfstatat` (79) | Handles `AT_EMPTY_PATH` by routing to `fstat`; synthesizes metadata for Binder/ashmem, proc attr, BPF pin metadata and SELinux enforce; otherwise translates path and forwards, then rewrites owner IDs/mode using xattrs, Guest UID/GID and proc-owner metadata. | Metadata is virtualized rather than Host truth. Path-following and `AT_SYMLINK_NOFOLLOW` semantics require differential tests. |
| `fstat` (80) | Synthesizes Binder metadata; rewrites SELinux attr memfd metadata, ashmem identity, selected log-pipe identity and proc ownership; otherwise forwards then modifies returned stat. | Descriptor identity is inferred partly from side tables and inode/device values. FD reuse, dup, fork and close races are important. |
| `faccessat` (48) | Special-cases Binder/ashmem/proc attr/SELinux; emulates read/execute access in selected image paths; denies write checks for selected Guest system paths and APK paths with `-EACCES`; otherwise translates and forwards, with open-based fallback for read access. | Access checks are deliberately synthetic. `faccessat2` (439) is intentionally not translated here and is expected to receive `ENOSYS` so callers may retry. |
| `fchmodat` (53), `fchmodat2` (452) | Resolves `/proc/self/fd/N` with readlink, checks Guest visibility, retries chmod by target path to avoid Host SELinux magic-link denial; otherwise checks Guest write ownership and forwards with `vm_mode_fix`. | Path-based chmod is substituted for descriptor-based behavior. Race between readlink and chmod, deleted files, symlink flags and dirfd semantics require hardening. |
| `mkdirat`, `unlinkat`, `utimensat`, `mknodat`, `statx` | Translates path, checks target ownership for mutating operations, special-cases existing mkdir target to return `EEXIST`, supports FD-based `utimensat(fd,NULL,...)`, applies virtual mode fix and forwards. | GuestFS policy is central. `statx` is grouped with mutators but does not get the write check. Validate flags and argument interpretation per syscall; the common call passes five args. |
| `fchown`, `fchownat` | Records synthetic owner metadata via xattrs for Guest data paths; returns success without changing Host ownership. `fchownat` outside `/data/` also returns success without a Host ownership operation. | Guest ownership is metadata virtualization only. Returning success for unsupported ownership changes can diverge from real Android behavior. |
| `readlinkat` (78) | Synthesizes `/proc/self/exe`, other-process exe under virtual mounts, Binder device FD names, SELinux daemon connection names and log pipe mapping; otherwise reads translated link, rewrites selected proc FD targets to Guest paths or `/dev/null`, then copies result. | Several Host paths are hidden. Validate buffer length, readlink truncation semantics, proc magic links and cross-process visibility. |
| `symlinkat` (36) | Re-roots absolute link targets through `xl`, checks parent write ownership and forwards; treats an existing `/data/user/0` symlink as success for child zygote behavior. | Absolute symlink target virtualization is present, but symlink escape and race safety need dedicated tests. |
| `linkat`, `renameat`, `renameat2` | Translates both paths, checks ownership on source and destination, forwards five arguments. | Hard-link and rename behavior depend on Host filesystem semantics and GuestFS ownership helper correctness. |
| `fchdir`, `chdir` | FD or target ownership is checked before Host chdir. | Working directory remains a Host process cwd; relative path operations depend on cwd being contained. |
| `getcwd` (17) | Reads Host cwd into scratch storage, requires Guest visibility, converts root path to Guest path and copies to Guest buffer; returns `ERANGE` if too small. | Correctness depends on path mapping and buffer validation. |
| `truncate`, xattr path calls | `truncate` and pathname xattr calls share a branch; SELinux xattrs are delegated to `se64_xattr` when active or synthesized in selected cases; write-like operations require GuestFS ownership. | xattr semantics and ownership must be audited with the SELinux daemon and GuestFS helpers. |
| `fsetxattr`, `fgetxattr`, `flistxattr`, `fremovexattr` | Delegates SELinux xattrs to `se64_xattr` if enabled; otherwise raw Host syscall. | Descriptor-based xattrs may touch Host-backed files. Ensure FD provenance is checked elsewhere. |
| `inotify_add_watch` (27) | Translates path and forwards. | Events originate from Host filesystem objects, not a fully virtual Guest mount namespace. |
| `close` (57) | Closes SELinux, netlink, Binder, ashmem, BPF ring-buffer and L4S bookkeeping, then closes Host FD. | Side-table cleanup is explicit. Audit dup/dup2/fcntl/close_range and fork inheritance for complete FD identity tracking. |
| `dup3` (24) | Preserves a special log descriptor mapping in one case; otherwise forwards, then clears target L4S socket state. | Only this dup variant is explicitly shown here. Audit `dup`, `fcntl(F_DUPFD*)`, dup2 and descriptor alias tracking. |
| `close_range` (436) | Uses `kf_close_range` with callback into this dispatcher so bookkeeping runs for each closed FD. | Good integration intent; validate CLOSE_RANGE_UNSHARE/CLOEXEC flags and partial failure semantics. |
| `epoll_ctl` (21), `ppoll` (73) | Special BPF ring-buffer descriptor handling, otherwise helper-based forwarding. | Synthetic FD integration must preserve readiness and close behavior. |

### 3.3 Identity, capabilities and process-visible kernel state

| Syscall | Source behavior | Guest-visible result and risk |
|---|---|---|
| `getuid/geteuid/getgid/getegid` (174–177) | Returns virtual real/effective IDs from `g_ruid`, `g_uid`, `g_rgid`, `g_gid`. | Guest identity is process-local emulated state, not Host credentials. |
| `setuid/setgid/setreuid/setresuid/setregid/setresgid` (143–149) | Validates transitions through `idp_ok3`, updates virtual fields and persists UID mapping via `ids_put` for UID changes. Denial returns raw `-1` (EPERM). | No Host setuid/setgid is issued. Verify supplementary groups, saved IDs, per-thread credential semantics and cross-process synchronization. |
| `setfsuid/setfsgid` (151–152) | Returns current virtual effective UID/GID; does not maintain an independent fsuid/fsgid field. | Incomplete Linux credential model: Guest calls that expect fsuid/fsgid changes may observe divergence. |
| `getresuid/getresgid` (148/150) | Writes real ID to first output and effective ID to second and third outputs. | Saved ID is represented as effective ID, not an independently tracked saved ID. Validate null pointers and output ABI. |
| `getgroups` (158) | Always returns 0. | Guest sees no supplementary groups. |
| `capget` (90) | Fills both capability data words with all effective/permitted bits set and inheritable bits zero. | Guest is told it has broad capabilities although Host capabilities are not granted. High semantic/security mismatch; capability-dependent code may take privileged paths that later fail. |
| `capset` (91) | Delegates to `idp_capset(g_uid,...)`, returns success. | Guest capability state is virtual. Need inspect `idpriv.h` to establish exact state and validation. |
| `prctl` (167) | Returns success; comment says only `PR_CAPBSET_DROP` reaches this branch. | Filter reachability is part of correctness. A changed filter could silently make unrelated prctl operations report success. |
| `personality` (92) | Returns success for 32-bit translator; forwards for native 64-bit. | Selective compatibility shim. |
| `mount/umount2/chroot/setgroups/unshare/setns` | Always returns success without performing the Host operation. | These syscalls do not create actual mount, namespace, chroot or group isolation. Guest mount state is implemented elsewhere (e.g. virtual mount rewriting). Success-with-no-op can mislead Guest init/services. |
| `reboot` (142) | Calls Host `exit_group(0)`. | Guest reboot is process exit, not a system-wide restart or Guest reboot lifecycle. |
| `uname` | For native 64-bit Guest, forwards then raises release string to a 5.4.0 floor for older Host kernels; translator path is not changed. | Kernel version is synthesized to satisfy Guest netd checks; it does not add kernel features. |
| `sysinfo` | Uses `sysinfo_fake`. | Synthetic resource view; inspect helper for consistency with memory/storage limits. |
| `statfs` | Returns synthetic SELinux filesystem type for SELinux paths; otherwise forwards and rewrites reported disk size/free space based on configured Guest storage/shared card. | Disk capacity is virtualized but backed by Host free space. Validate overflow, block-size zero, storage quota and concurrent instances. |
| `getpid/gettid` | Not handled in this switch and therefore default to `ENOSYS` unless outer dispatch/filter paths or `g_trace==2` route them differently. | Must not infer Guest PID virtualization from the UID code. Confirm the outer `trap2` behavior and filter rules. |

### 3.4 Socket, netlink and network behavior

| Syscall | Source behavior | Guest-visible result and risk |
|---|---|---|
| `socket` (198) | AF_KEY returns a `/dev/null` FD. Some netlink sockets pass through; other AF_NETLINK cases return a synthetic AF_UNIX datagram socketpair registered as a netlink stand-in. | Netlink is partly emulated. Some protocols get canned responses or no-op behavior; not a full kernel netlink implementation. |
| `bind/connect` (200/203) | Netlink stand-ins return success. Real netlink calls pass through with selected bind refusal masked. Other Unix-domain addresses go through `unix_addr` path rewriting. Connect may be routed through TUN/HTTP capture helpers first. | Unix socket namespace and network routing are translated selectively. Validate abstract namespace handling, pathname containment and socket FD lifetime. |
| `getsockname/getpeername` (204/205) | Synthesizes netlink local address; otherwise forwards and rewrites Unix socket address back to Guest path. | Address lengths and truncation must match kernel ABI exactly. |
| `setsockopt` (208) | Emulates Android L4S option state; netlink permits selected timeout options and no-ops most others; retries unprivileged buffer-force options as ordinary buffer options; records VPN socket mark; masks SO_MARK refusal. | Guest sees success for options not actually installed. This is compatibility, not equivalent network policy enforcement. |
| `getsockopt` (209) | Emulates SELinux/virtual-mount SO_PEERSEC, Android drop reason, L4S state and SO_MARK; rewrites SO_PEERCRED UID/GID using sidecar Guest ID records; otherwise forwards and logs unknown Android private options. | Peer credentials are synthesized; other options may be synthetic or Host-backed. Ensure returned lengths and user pointers are validated. |
| `sendto` (206) | Handles synthetic netlink messages; routes through TUN or HTTP debugger hooks; otherwise `send_retry`. | Network traffic may be intercepted by user-space VPN/debugger, but fallback is Host socket traffic. |
| `sendmsg` (211) | Handles netlink iovecs; optional TUN capture; fixes malformed 64-bit `msg_controllen` in a copied header when no control buffer or high bits are invalid; retries ENOBUFS up to 100 times with 5 ms sleep and increased SO_SNDBUF. | Corrects a specific observed ABI bug and retries congestion. Validate ancillary FD passing, SCM_RIGHTS, malformed iovecs and timeout budget. |
| `writev` (66) | Synthetic netlink FD uses local handler; otherwise raw Host writev. | Netlink requests sent via writev are handled locally; ordinary descriptors are Host-backed. |
| `setsockopt/getsockopt` private Android options | L4S and drop-reason values are synthesized; unknown private options log ENOPROTOOPT. | New Android releases may require additional options; logging is diagnostic, not compatibility. |
| `socketpair` | Used internally for synthetic netlink; not a dedicated Guest switch case. | Direct Guest socketpair behavior depends on filter and fallback. |

### 3.5 Binder, ashmem, ION, DMA heap, input and other Android device calls

| Entry point | Source behavior | Guest-visible result and risk |
|---|---|---|
| `openat("/dev/binder")`, `/dev/hwbinder`, `/dev/vndbinder` | Returns `binder_open` synthetic FD, with device-specific socket routing. | Binder is userspace daemon/client emulation; it is not Host Binder device access. |
| `ioctl` (29) Binder command family | Dispatches Binder ioctls to `binder_ioctl`. | Must be assessed with Binder protocol audit: transaction buffer relocation, FD passing, thread looper, death notifications and ABI versions. |
| Binder `mmap` | Routes shared writable mapping requests to `binder_mmap`. | Guest Binder buffers are managed by userspace emulation; mapping bounds and per-process ownership are critical. |
| `/dev/ashmem` open/ioctl | Opens memfd-backed region through `ashmem_open`; ashmem ioctl commands go through `ashmem_ioctl`; descriptor recognition uses side table and readlink fallback. | Ashmem is approximated with memfd and ioctl emulation. Seals, pin/unpin, fd passing and descriptor reuse need tests. |
| `/dev/ion`, DMA heap | Opens named memfd stand-ins; ION and DMA-heap ioctls route to emulation helpers. | Not a real ION/DMA heap allocation or Host DMA-BUF exporter. |
| DMA-BUF ioctl | Selected no-op ioctls are accepted for recognized dma-buf FDs. | No-op acceptance can conceal unsupported synchronization or allocation semantics. |
| `/dev/input/*` | Synthetic AEmulator touchpad, keyboard, stylus, gamepad and event paths route to input helpers; input ioctl family is emulated. | Input device ABI is synthesized; no claim of Android InputFlinger integration or multi-instance input isolation is established here. |
| framebuffer ioctl | `0x4600` ioctl family routes to `fb_ioctl`. | Legacy framebuffer interface emulation, not proof of modern Composer/Gralloc compatibility. |
| `/dev/net/tun` | TUN node and ioctl helpers route through `tun_open` / `tun_ioctl`. | User-space TUN emulation/capture is present; actual VPN routing and permissions depend on host service and app constraints. |
| emulator-only qemu/goldfish nodes | Returns `ENOENT` for selected emulator-only device paths. | Guest is intentionally told these nodes are absent. |

### 3.6 Signals and miscellaneous syscall compatibility

- `rt_sigaction` (134) prevents Guest replacement of SIGSYS; wraps selected fatal signal handlers through `fatal_relay`; removes SIGSYS from masks; for native 64-bit also makes SIGILL deliverable and sets SA_NODEFER for SIGILL; 32-bit translator handlers are wrapped through `relay32`.
- `rt_sigprocmask` (135) edits the signal mask in the active ucontext rather than issuing an ordinary Host mask syscall. SIGSYS, SIGKILL and SIGSTOP are removed; native 64-bit also removes SIGILL; crash mode removes additional fatal signals.
- `timer_create` (107) maps alarm clocks to ordinary clocks.
- `timerfd_create` (85) retries unsupported alarm clocks using ordinary monotonic/realtime clock IDs.
- `sched_setscheduler` (119) masks EPERM as success.
- `prlimit64` (261) masks EPERM for RLIMIT_MEMLOCK increases as success.
- `setrlimit` (164) masks EPERM for RLIMIT_MEMLOCK as success.
- `mlock`, `munlock`, `mlockall`-family (228/230/284) masks ENOMEM/EPERM as success.
- `bpf` (280) is a broad stand-in: pinned map descriptors are opened from notes; ring buffers become empty memfds; map info is synthesized; map lookups return zeros or ENOENT; deletes/iteration return ENOENT; selected create/load/query operations return placeholder FDs or canned success. It does not attach real Host eBPF programs.
- `rt_sigaction`, `rt_sigprocmask`, `uname`, `ioctl`, `socket`, `bpf` and the identity cases contain extensive direct Guest-pointer reads/writes. Pointer validity, alignment and concurrent mutation must be validated by the surrounding trap implementation.

## 4. Error and return-value patterns

1. **Explicit Linux-style errors:** path translation errors propagate from `err`; common policy denials use `-GUESTFS_EACCES`; absent virtual nodes return `-ENOENT`; unsupported execveat-relative-dirfd returns `-ENOSYS`; short output buffers return `-ERANGE`; invalid signal-mask operation returns `-EINVAL`.
2. **Raw Host syscall errors:** pass-through calls return the raw negative syscall result unchanged.
3. **Masked errors:** selected EPERM/ENOMEM/ENOBUFS failures become success or are retried. Examples include scheduler, memlock, mlock, SO_MARK and sendmsg.
4. **Synthetic success:** mount/chroot/unshare/setns/setgroups, fchown paths, selected SELinux operations, many netlink options and BPF commands report success without a corresponding Host kernel operation.
5. **Unknown calls:** default is `-ENOSYS`, except `g_trace == 2`, which forwards the raw syscall. This debug mode materially changes the security and compatibility policy and must never be treated as production-safe by default.
6. **Inconsistent errno conventions to verify:** some branches return literal `-1` (EPERM) rather than a named constant; verify raw syscall ABI expectations and caller-side conversion. Ensure no helper returns libc-style `-1` with errno stored elsewhere.

## 5. Guest/Host isolation findings

### What is actually virtualized

- Selected absolute paths and selected proc/sys/device views.
- Guest UID/GID values and selected owner/mode metadata.
- Binder, ashmem, ION/DMA heap, input, netlink and BPF-facing interfaces.
- Some network socket options, peer credentials, SELinux views and kernel release/resource reports.
- Some filesystem write authorization through GuestFS helper policy.

### What remains Host-backed

- The process address space and Host VMAs.
- Most file descriptors and filesystem operations after translation.
- Host socket operations and ordinary network traffic when not captured.
- Host kernel scheduling, signals, futexes and process/thread primitives not specifically handled here.
- Host DAC, Android app sandbox and Host SELinux enforcement.
- Host storage capacity and free space, even where reported Guest capacity is rewritten.

### Isolation conclusions

This is a syscall compatibility/virtualization layer inside a Host process, not an independent Guest kernel or Linux namespace. Guest root/capability values are not Host root/capabilities. Returning success for mount/chroot/unshare/setns does not establish a mount namespace, chroot boundary or network namespace. The actual security boundary remains the Android application sandbox and Host SELinux plus the correctness of every path/FD translation and synthetic device protocol.

## 6. High-priority correctness and security risks

| ID | Risk | Evidence / reason | Required ZeroDroid action |
|---|---|---|---|
| SYSC-01 | Guest pointer validation | Multiple cases dereference user pointers directly (capget, identity, signal masks, ioctl payloads, socket options, BPF attrs). | Centralize safe copy-in/copy-out, validate lengths/alignment/overflow, avoid direct dereference of mutable Guest memory. |
| SYSC-02 | Path confinement | Lexical path normalization plus dirfd and proc-fd rewrites; symlink and magic-link behavior is complex. | Implement fd-relative openat2-style containment where available or equivalent race-resistant component walk; test symlink swaps, proc magic links and deleted paths. |
| SYSC-03 | False-success privileged syscalls | mount/chroot/unshare/setns/setgroups, fchown, prctl and resource operations can report success without effect. | Define an explicit compatibility policy per Android release and return truthful errors unless a real virtual state is maintained. |
| SYSC-04 | Capability over-reporting | capget reports all effective/permitted bits while Host has app privileges only. | Maintain a coherent Guest capability model and ensure every capability-gated operation is emulated or denied consistently. |
| SYSC-05 | UID/GID semantic gaps | Saved IDs collapse to effective IDs; fsuid/fsgid changes are not tracked; groups are always empty. | Model all four UID/GID slots and supplementary groups per Guest task/process, including fork/exec inheritance. |
| SYSC-06 | FD bookkeeping | Synthetic FDs tracked across close/dup/close_range, but full dup/fcntl inheritance and descriptor reuse paths need audit. | Introduce typed FD registry with generation IDs and explicit clone/exec/SCM_RIGHTS semantics. |
| SYSC-07 | Host socket leakage | Ordinary socket operations can pass through directly. | Make network policy explicit; isolate DNS, Unix sockets, abstract namespace and raw/netlink protocols; avoid accidental Host service access. |
| SYSC-08 | Incomplete BPF semantics | BPF stand-ins return canned/empty values and fake map metadata. | Maintain a versioned per-command ABI matrix; reject unsupported commands instead of broad default success. |
| SYSC-09 | Memory feature mismatch | Synthetic mmap/memfd/madvise behavior and page-size assumptions. | Test 4 KiB and 16 KiB devices; validate W^X, MAP_FIXED, memfd seals and shared JIT mappings. |
| SYSC-10 | Error masking hides failures | EPERM/ENOMEM become success for several operations. | Log structured compatibility decisions and expose diagnostics; test dependent Guest behavior when operation is a no-op. |
| SYSC-11 | Process identity mismatch | getpid/gettid are not handled in this switch; mount namespace and process syscalls are no-op. | Audit outer trap2 and process virtualization end-to-end before claiming Guest PID/TID isolation. |
| SYSC-12 | SELinux layering | Guest SELinux daemon and fake selinuxfs coexist with Host SELinux. | Separate Guest policy decisions from Host permission checks; never let Guest labels become Host authorization inputs. |
| SYSC-13 | Concurrency and side tables | Global arrays/state for ashmem, Binder, L4S and other descriptors; some keyed by raw FD. | Add synchronization/generation-safe handles and fork/exec cleanup tests. |
| SYSC-14 | Debug pass-through mode | `g_trace == 2` forwards otherwise unknown syscalls. | Compile-time or runtime gate out of production; prove environment/config cannot enable it unexpectedly. |

## 7. ZeroDroid syscall policy proposal

Do not copy the AEmulator policy as-is. Every syscall should receive one explicit policy outcome:

- **EMULATE:** maintain Guest state and implement semantics in user space.
- **REDIRECT:** translate a Guest object/path into a controlled Host object.
- **TRANSLATE:** adjust ABI/arguments/results for a known kernel or Android compatibility mismatch.
- **PASS_THROUGH:** forward only after an allowlist and argument/FD safety review.
- **DENY:** return a deterministic Guest-visible errno.
- **UNSUPPORTED:** return ENOSYS/EOPNOTSUPP where the Guest can legitimately fall back.

Required rule: no success-with-no-op unless the Guest-visible state is actually updated or the operation is documented as an intentionally inert hint with a tested fallback.

## 8. Validation matrix required before implementation claims

| Test area | Minimum tests |
|---|---|
| Path/FD | absolute and relative paths; dirfd; symlink escape; proc magic links; rename race; deleted FD; dup/dup3/fcntl; close_range; shared storage boundaries |
| Metadata | stat/newfstatat/statx/fstat; UID/GID/mode; xattrs; ACL; hard links; symlink nofollow |
| Credentials | real/effective/saved/fs UID/GID; supplementary groups; capget/capset; failed transitions; child inheritance |
| Memory | mmap flags; MAP_FIXED collision; memfd seals; shared mappings; JIT dual mapping; madvise; 4 KiB/16 KiB pages |
| Network | TCP/UDP; Unix pathname/abstract sockets; DNS; netlink; SCM_RIGHTS; SO_PEERCRED; SO_PEERSEC; timeout; TUN; VPN |
| Android devices | Binder/hwbinder/vndbinder; ashmem; ION/DMA heap; DMA-BUF; input; framebuffer; ioctl malformed payloads |
| Signals | signal masks; SIGSYS nesting; SIGILL relay; action restore; alternate stack; thread exit during handler |
| Resource/kernel | uname; sysinfo; statfs; memlock; scheduler; timers; BPF maps/ring buffers |
| Error semantics | every branch's success, negative errno, retry and masked-error behavior |

No validation gate is marked passed by this source audit.

## 9. Next source-review sequence

1. Audit `clone`/`clone3`, fork-style fallback, thread creation, TLS, futex, clear-tid, robust-list and signal inheritance.
2. Trace `execve`/`execveat`, ELF loading, dynamic linker handoff, FD inheritance and seccomp state across process replacement.
3. Review `guestfs_*`, `idpriv.h`, `vmount.h`, `tunemu.h`, `selinux64.h`, `kfeat.h` and Binder helpers to prove the contracts relied upon above.
4. Compare the baseline runner branch-by-branch and record only verified semantic deltas.
5. Build and run the test matrix on real Android devices; source inspection alone cannot establish compatibility.
