# Guest File Descriptor Lifecycle and close_range Audit

- Repository: `msmt2018/ZeroVMDroid`
- Branch: `main`
- Scope: AEmulator-Plus close_range compatibility helper, close/dup/fcntl handling, Binder FD bookkeeping and SCM_RIGHTS, socket/netlink helper descriptors, CLOEXEC and runner exec inheritance.
- Evidence: source inspection only. No build, descriptor stress test, syscall trace or real-device test was performed.

## 1. Audited revisions

| File | Blob SHA | Lines |
|---|---|---:|
| `third_party/upstream/AEmulator-Plus-main/native/guest64/kfeat.h` | `999babd6e5e427c781e507172237a4d97c95dfea` | 495 |
| `third_party/upstream/AEmulator-Plus-main/native/guest64/37/run64.c` | `e2863bdf4228ffdeaaabe5759897d7445629cc79` | 3,544 |
| `third_party/upstream/AEmulator-Plus-main/native/guest64/37/bclient.c` | `9d11a283f601238c4f72042eaef45930a2a05641` | 680 |
| `third_party/upstream/AEmulator-Plus-main/native/guest64/37/binderd.c` | `afb64cd22b009167303141279a63de045f738aa4` | 779 |

## 2. FD model and ownership observations

The runner uses Host file descriptors as Guest-visible descriptors. It selectively virtualizes operations and maintains side tables for descriptors whose semantics are not ordinary Host FDs:

- Binder/HwBinder/VndBinder: Guest-visible descriptor number mapped to a userspace daemon socket and per-thread connections.
- Netlink emulation: Guest-visible descriptor paired with a Host Unix socketpair peer.
- SELinux pseudo-files: descriptor-indexed state managed by the SELinux compatibility layer.
- Ring-buffer stand-ins: descriptor and epoll/eventfd relationships.
- L4S state: small descriptor-indexed offset table.
- ashmem and DMA/ION stand-ins: memfd-backed objects recognized by memfd name and operations.
- ordinary files, pipes, eventfds, sockets and memfds: mostly delegated to Host kernel semantics.

The implementation does not show one unified FD registry. Each subsystem owns its own fixed-size or descriptor-indexed table. Therefore a descriptor operation that changes a numeric FD without passing through each subsystem's close/dup hooks can leave stale or missing metadata.

## 3. close_range kernel feature probe

`kfeat.h` defines syscall 436 and probes it in a forked child. The probe calls `close_range(0x7ffffff0, 0x7fffffff, 0)`; success means the kernel is treated as supporting the syscall. The feature result is cached by kernel build identity under the Guest root.

When the feature is missing, the seccomp filter traps syscall 436 and dispatches to `kf_close_range()`. When the kernel supports it, the Guest call passes to the Host kernel directly.

This is a runtime feature probe rather than a kernel-version check, which avoids assuming that an Android kernel's release string fully describes its syscall support. The probe still only tests the plain close operation with flags zero; it does not independently verify CLOEXEC or UNSHARE behavior.

## 4. kf_close_range implementation

The helper accepts only flag bits 2 and 4 (Linux `CLOSE_RANGE_UNSHARE` and `CLOSE_RANGE_CLOEXEC`) and rejects other bits or `first > last` with EINVAL.

It opens `/proc/self/fd` using `O_DIRECTORY | O_CLOEXEC`, enumerates numeric entries using getdents64 and skips its own directory FD. For each matching descriptor:

- if CLOEXEC is set, it calls F_GETFD and then F_SETFD with FD_CLOEXEC added;
- otherwise, it calls the runner's `one` callback, which routes to `trap2_base(NR_close)` so subsystem-specific close hooks run.

If procfs cannot be opened, it loops over descriptor numbers directly. Both paths cap work at descriptor 4095. The function closes its own proc directory FD and returns zero.

### 4.1 Critical semantic defect: UNSHARE is accepted but not implemented

The helper explicitly accepts `CLOSE_RANGE_UNSHARE` (bit 2), but never unshares the FD table. Its own comment says the FD table stays shared because the runner does not allow `unshare(CLONE_FILES)`.

Consequences:
- `close_range(first, last, CLOSE_RANGE_UNSHARE)` is treated like ordinary close_range and closes descriptors in the shared table.
- `CLOSE_RANGE_UNSHARE | CLOSE_RANGE_CLOEXEC` sets CLOEXEC on the shared table instead of first creating a private descriptor table.
- In a multi-threaded process, this can affect other threads and violates the requested Linux semantics.

This is not a harmless unsupported flag: the implementation should either implement the semantics or return an explicit unsupported error rather than silently accepting it.

### 4.2 Descriptor range truncation

The helper caps enumeration at FD 4095 even when `last` is greater. If the Guest asks to close or mark CLOEXEC for a range above 4095, descriptors above the cap remain unchanged while the helper returns success.

The procfs fallback has the same cap. The kernel syscall's range uses unsigned descriptor values and can cover descriptors above this fixed threshold. The implementation therefore does not implement the full requested range.

### 4.3 Enumeration and concurrent mutation

Enumerating `/proc/self/fd` and then operating on numeric descriptors is not atomic. Another thread can close and reuse a descriptor between getdents64 and F_GETFD/F_SETFD/close. This can cause the helper to affect a different object from the one enumerated. The proc directory itself is skipped, but no synchronization prevents other threads from mutating the descriptor table.

The fallback numeric loop has the same race and performs up to 4096 F_GETFD calls. The procfs route is more efficient but still cannot provide kernel-atomic close_range semantics.

### 4.4 Error handling

The helper ignores the return value from the subsystem close callback and generally returns success after enumeration. It also treats getdents64 returning a negative error like end-of-enumeration because the loop simply breaks on `n <= 0`. Thus partial enumeration or close failures can be reported as success.

It does not visibly validate malformed dirent record lengths against the remaining buffer before reading fields. The kernel-generated procfs records are trusted, but a hardened helper should still bounds-check each record.

### 4.5 CLOEXEC path

The CLOEXEC path uses F_GETFD followed by F_SETFD. It preserves existing descriptor flags by OR-ing FD_CLOEXEC. This is functionally the expected per-FD operation when the descriptor remains stable, but it is not atomic with concurrent close/reuse. F_SETFD errors are ignored, and the function still reports success.

## 5. close() bookkeeping

The trapped close path runs subsystem cleanup before the raw Host close:

1. SELinux descriptor state cleanup.
2. Netlink emulation cleanup, including closing the socketpair peer.
3. Binder descriptor cleanup, including shutting down per-thread daemon sockets and forgetting descriptor table entries.
4. ashmem descriptor marker reset.
5. Ring-buffer / epoll stand-in cleanup.
6. L4S state cleanup.
7. Raw Host close.

The close handler is important: simply calling raw close would leave internal side tables stale. The close_range fallback deliberately calls this same handler for every FD it closes.

However, cleanup is keyed primarily by the numeric FD. Descriptor reuse, aliases created through dup/fcntl and implicit close performed by dup3 can bypass expected cleanup. Side tables must model open-file-description identity and alias counts, not only one integer FD.

## 6. dup, dup3 and fcntl gaps

### 6.1 dup3

The runner traps `dup3`. After the Host syscall succeeds, it calls `l4s_forget(newfd)` because the target number now refers to a different socket.

The code does not invoke the full close hook for the target FD that dup3 atomically replaces. It does not visibly clear Binder, netlink, SELinux, ashmem or ring-buffer side-table state associated with the replaced target before the new descriptor takes that number.

This can leave stale metadata attached to a reused numeric descriptor. It is especially relevant if a Binder/netlink-managed descriptor is overwritten by dup3.

### 6.2 dup and fcntl duplication

The seccomp trapped syscall list includes dup3 but not the AArch64 `dup` syscall 23 or `fcntl` syscall 25. Therefore dup and F_DUPFD/F_DUPFD_CLOEXEC operations are handled directly by the Host kernel and do not update the runner's Binder/netlink/SELinux side tables.

A duplicated Binder FD is not added to `g_bfds`, whose lookup matches only the original numeric FD recorded by binder_open. The duplicated FD may therefore fail Binder-specific ioctl/mmap/close behavior or be treated as an ordinary FD. The same general risk applies to other descriptor classes with numeric side tables.

F_DUPFD_CLOEXEC sets the kernel flag correctly, but does not solve side-table alias registration. Conversely, F_SETFD can change CLOEXEC on a tracked descriptor without notifying the runner; the kernel flag itself remains authoritative for exec closure.

### 6.3 Required distinction

FD flags are per descriptor, while file status flags and the underlying open-file description may be shared across duplicates. Runtime metadata must track:
- descriptor number and per-FD flags;
- open-file-description identity;
- subsystem object identity;
- alias/reference count;
- ownership and cleanup policy.

## 7. Binder descriptor and daemon socket lifecycle

### 7.1 Open and per-thread connections

`binder_open()` creates a Host Unix `SOCK_SEQPACKET` connection to the configured Binder daemon socket. The socket receives `SOCK_CLOEXEC` only when the Guest open flags request `O_CLOEXEC`. The returned FD is registered in a fixed eight-entry `g_bfds` table, with a matching daemon socket path.

The Binder front end keeps per-thread state in a 509-entry table. Each Guest thread can have its own daemon socket connection. Binder, HwBinder and VndBinder are selected by separate configured socket paths.

### 7.2 Close behavior

`binder_closed(fd)` shuts down per-thread daemon sockets associated with the closed Binder FD, marks those thread records invalid and clears the matching entry in `g_bfds`.

The daemon treats closure of the main process connection as process death and maintains transaction/FD resources associated with that process. The implementation uses one connection per Guest thread, so cleanup must be correct across thread exit, process exit, fork and descriptor aliasing.

### 7.3 Binder FD transfer

The client encodes file descriptors in SCM_RIGHTS control messages. The daemon receives them with `MSG_CMSG_CLOEXEC`, stores them for transactions, and passes descriptors back with SCM_RIGHTS. The client also receives with `MSG_CMSG_CLOEXEC`, then places received descriptor numbers into Guest Binder transaction objects.

The client closes the temporary large-transaction memfd after sending it and closes received descriptors that are not consumed by a transaction. The daemon closes held descriptors and transaction memfds when transaction state is released.

This is a real FD-passing path and has correct intent to make received internal descriptors CLOEXEC. However, the received descriptors are not visibly registered into every runner subsystem's side tables. Binder object translation and FD transfer need explicit tests for duplicated Binder device FDs, ordinary FDs, nested FD arrays, malformed SCM_RIGHTS, truncation and process teardown.

## 8. Other subsystem FD observations

### 8.1 Netlink

The netlink emulator creates socketpair endpoints and records a Guest FD plus peer FD in a fixed 32-entry table. The close handler closes the peer and clears the table entry.

The table's explicit `used` bit fixed a previous FD-0 ambiguity. However, dup/dup3 replacement and F_DUPFD paths do not update aliases. A descriptor duplicated by the Guest may not be recognized by `nl_find_peer()`; closing the original can close the peer while the duplicate remains open.

### 8.2 Ring-buffer stand-ins

The ring-buffer emulation associates epoll descriptors with memfd/eventfd stand-ins in a fixed 32-entry table. Closing a stand-in or epoll FD triggers `rb_closed()`. Duplication and implicit target replacement still need to be reconciled with the table's numeric-FD assumptions.

### 8.3 ashmem, ION and DMA heap

These are primarily recognized through memfd names and file metadata rather than a complete descriptor registry. Some objects are created with MFD_CLOEXEC; others honor Guest flags. The effective behavior therefore depends on each creation path and later FD flag changes.

### 8.4 Graphics

The inspected runner and Binder files establish Binder/SCM_RIGHTS FD transport, but they do not establish a unified graphics-buffer FD ownership registry. The graphics bridge has separate transport and buffer implementation files. Do not assume that Binder FD tracking automatically covers graphics buffer lifetime or that all Guest graphics buffers are memfd-backed. A separate graphics buffer/fence audit is required.

## 9. FD inheritance across runner re-exec

The Guest exec path re-executes the runner through Host `execve`. Host kernel CLOEXEC semantics therefore govern which descriptors survive:

- descriptors without FD_CLOEXEC survive;
- descriptors with FD_CLOEXEC are closed during exec;
- the runner does not visibly walk all descriptors and reconstruct them individually during re-exec;
- internal daemon sockets or storage descriptors can survive unintentionally if created without CLOEXEC;
- a descriptor that survives while its userspace side table is reset/reinitialized can become unusable or misclassified.

The Binder client has a process-ID change path that resets Binder tables when a process is detected as a fork child. This is not a complete exec lifecycle protocol. Exec replaces the image but preserves non-CLOEXEC descriptors, so descriptor state and side tables need a deliberate bootstrap contract.

The environment-based `AEMU64_*` state re-establishes daemon socket paths, not the existing live socket FDs. The new runner can reconnect when a Guest Binder FD is opened; that is distinct from inheriting a live Binder FD.

## 10. Plus versus baseline

| Area | Baseline | Plus |
|---|---|---|
| close handler | subsystem cleanup then Host close | same core path |
| close_range | no audited fallback | feature probe and procfs enumeration stand-in |
| CLOEXEC range | delegated only to kernel | fallback sets FD_CLOEXEC with fcntl |
| UNSHARE | no fallback | accepted but not implemented |
| dup3 | trapped, partial L4S cleanup | same behavior |
| dup / fcntl | Host kernel direct | Host kernel direct |
| Binder | fixed numeric FD table and per-thread daemon socket | same design with extended protocol and cleanup |
| SCM_RIGHTS | Binder private protocol FD passing | explicit MSG_CMSG_CLOEXEC receive paths |

## 11. ZeroDroid requirements

1. **Create one authoritative FD registry per Guest instance.** Track Guest FD, Host FD/open-file-description identity, subsystem type, owner, per-FD flags, reference count, lifecycle and instance ID.
2. **Centralize all descriptor mutation paths.** Handle close, close_range, dup, dup2/dup3, fcntl F_DUPFD*, F_SETFD, SCM_RIGHTS receive, pid/exec transitions and implicit replacement atomically.
3. **Implement close_range semantics exactly.** Support UNSHARE by creating a private FD table before applying the range; support CLOEXEC without closing; do not silently accept unsupported flags.
4. **Avoid procfs enumeration as the correctness path.** A userspace fallback cannot reproduce atomic kernel close_range behavior under concurrent descriptor mutation. If no correct implementation is possible, return ENOSYS or another documented error rather than success with partial effects.
5. **Remove arbitrary FD 4095 cap.** Respect the full unsigned range or explicitly reject unsupported ranges.
6. **Propagate errors.** Return the first meaningful failure according to the syscall contract; do not ignore getdents64, F_SETFD or close callback failures.
7. **Model open-file descriptions and aliases.** Binder/netlink/graphics metadata must survive dup correctly and be released only after the final alias closes.
8. **Separate descriptor ownership from FD number.** Never infer object identity from a reused numeric descriptor.
9. **Define CLOEXEC defaults for runtime-internal FDs.** Daemon channels, graphics transports, storage handles, eventfds, diagnostics and temporary memfds need explicit inheritance policies.
10. **Treat SCM_RIGHTS as a first-class import/export boundary.** Validate ancillary lengths, truncation flags, FD count, ownership transfer, CLOEXEC and failure cleanup.
11. **Keep graphics FD/fence audit separate.** Audit buffer handles, sync fences, import/export, cross-process lifetime and multi-instance isolation independently.
12. **Test multithreaded close/dup/exec races.** Include descriptor reuse, FD 0/1/2, high descriptors, Binder aliases, SCM_RIGHTS, exec failure and process death.

## 12. Required validation gates

| Gate | Required evidence |
|---|---|
| FD-01 | close_range flags 0, UNSHARE, CLOEXEC and combined flags against kernel behavior |
| FD-02 | first/last boundary, inverted range, UINT_MAX and descriptors above 4095 |
| FD-03 | procfs unavailable, getdents errors, malformed records and partial close failures |
| FD-04 | concurrent open/close/dup while close_range enumerates |
| FD-05 | close_range CLOEXEC followed by exec: only selected descriptors close |
| FD-06 | UNSHARE in a multithreaded process: other threads retain original descriptor table |
| FD-07 | dup, dup3, F_DUPFD and F_DUPFD_CLOEXEC on Binder/netlink/SELinux/ring-buffer descriptors |
| FD-08 | dup3 replacing a tracked target FD and cleanup of the replaced object |
| FD-09 | Binder/HwBinder/VndBinder open, ioctl, mmap, close, thread exit and process exit |
| FD-10 | SCM_RIGHTS round-trip, MSG_CMSG_CLOEXEC, malformed ancillary data and FD exhaustion |
| FD-11 | Binder transaction containing ordinary FD, Binder FD and nested FD array |
| FD-12 | internal daemon/socket/storage/graphics FD inheritance across repeated exec |
| FD-13 | FD 0/1/2 close/reuse and high-FD pressure |
| FD-14 | multi-Guest instance FD isolation and teardown |

No validation gate is marked passed by this source audit.

## 13. Source references

- Feature probes and syscall constants: `kfeat.h` lines 25–113.
- `kf_close_range()`: `kfeat.h` lines 383–419.
- close callback and syscall dispatch: `run64.c` lines 1837–1864.
- dup3 and close handling: `run64.c` lines 2329–2359.
- close_range seccomp trap: `run64.c` lines 3158–3161.
- Binder FD table/open/close: `bclient.c` lines 39–46, 119–188, 416–430.
- Binder SCM_RIGHTS send/receive: `bclient.c` lines 217–227 and 310–369.
- Binder daemon FD lifecycle: `binderd.c` lines 335–395, 504–527 and 702–736.
- Runner re-exec FD behavior: [12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md](12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md), section 5.

## 14. Next review sequence

1. Audit Guest graphics buffer and fence FD ownership, including GL bridge transport, import/export and multi-instance isolation.
2. Trace Android 8–18 Bionic dynamic linker and runtime descriptor expectations.
3. Define ZeroDroid's per-instance FD registry and exec/close transaction contract.
4. Build a descriptor stress harness and run it against supported Android kernel versions.
