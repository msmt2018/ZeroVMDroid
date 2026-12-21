# AEmulator Source Research

## Audit scope and evidence

This document records repository-tree and source-file evidence from the imported snapshots under `third_party/upstream`. Tree enumeration used Git object tree SHAs and recursive subtree requests, rather than a single truncated repository-wide recursive request. The snapshot audit is complete at the path-list level for the two named AEmulator trees; source semantics review remains in progress.

| Snapshot | Upstream repository | Imported revision | Tree SHA | Files | Directories | Recursive tree |
|---|---|---|---|---:|---:|---|
| AEmulator-main | https://github.com/uxazu/AEmulator | `3b97ed585e484395c455aca7338d7ddcbf955d9f` | `3e982701d71215414377ca6c1152e75853895151` | 2,039 blobs | 169 | not truncated |
| AEmulator-Plus-main | https://github.com/somerandomusernam2/AEmulator-Plus | `98576099b268ccd6fc6c4cce848b77b8e6c71da6` | `1cc4f7d3b49677b4db4dbe0c5424e264656111b3` | 5,353 blobs | 457 | not truncated |

The imported snapshot manifests are in the ZeroVMDroid Git tree. Both UPSTREAM.md files state full clone import with recursive submodule checkout and Git LFS materialization, and preservation of upstream LICENSE/COPYING/NOTICE files. The exact upstream revisions above come from those manifests. Do not treat the fork as a clean-room implementation or assume all files are authored by the upstream project.

## Confirmed build layout

Both snapshots contain root `settings.gradle.kts`, root `build.gradle.kts`, Gradle wrapper and `app/build.gradle.kts`. Therefore the earlier provisional statement that no root Gradle entry was visible must not be interpreted as applying to the embedded AEmulator snapshots. The outer ZeroVMDroid root and each embedded upstream root are separate scopes. AEmulator-Plus additionally contains native Android.bp and extensive native C/C++ sources.

## File inventory summary

AEmulator-main recursive tree: 2,039 blobs; notable extension counts include 1,186 `.so`, 148 `.rc`, 97 `.c`, 60 `.kt`, 28 `.java`, 24 `.h`, 20 assembly `.s`, and 196 `.xml`. The high shared-object count indicates bundled engine/runtime payloads are a substantial part of this snapshot; it is not evidence that these binaries are source-built or suitable for ZeroDroid reuse.

AEmulator-Plus-main recursive tree: 5,353 blobs; 4,048 paths are under `app/`, 1,106 under `native/`, 93 under `tools/`, 48 under `docs/`, 19 under `rom/`, and 14 under `tests/`. It contains a large set of native sources, Android assets, Guest version-specific runtime files and SELinux/Binder/graphics components.

## First-pass source map: native execution

The most relevant native execution files observed in AEmulator-main include:
- `native/guest64/21/run64.c` through `native/guest64/37/run64.c` — release-specific ARM64 native runner variants.
- `native/guest64/37/bclient.c`, `binderd.c`, `bproto.h` — Binder front end, daemon and private wire protocol.
- `native/guestshim/aemushim.c`, `ashmem.c`, `crash.c` — guest compatibility and shims.
- `native/hostjni/dhdrun.c`, `hostjni.c`, `slot.c` — Android/JNI host integration.
- `native/glbridge/guest.c`, `host.c`, `common.h` — GLES command bridge.
- `native/glbuf/glbuf.c`, `native/glroute/route.c`, `native/glsplit/split.c` — graphics buffer and dispatch support.

AEmulator-Plus retains the runner/Binder/GL bridge paths and adds substantial native subsystems, including:
- `native/guest64/37/run64.c`, `bclient.c`, `binderd.c`.
- `native/aemu_selinux/src/aemuseld.c` and the aemusel policy/filesystem/server/client implementation.
- `native/selinux64_state.h` (included by runner) and related SELinux bridge code.
- `native/glbridge/guest.c`, `host.c`.
- Additional native archive, allocation, HAL and compatibility code.

These are path-level findings plus focused source reads, not a complete line-by-line audit of every native file.

## Focused source findings

### ARM64 runner

The Plus runner identifies itself as executing firmware ARM64 programs natively on an ARM64 phone. It keeps the Guest linker and Bionic and uses a seccomp filter with SIGSYS handling to redirect selected Guest-world calls (including paths, IDs, ashmem and exec) into the image root. Runner code uses raw syscall wrappers and defines syscall numbers locally. It includes a large amount of compatibility behavior for filesystem paths, UID/GID views, ashmem/memfd, ION-like allocations, process state and Guest kernel interfaces.

This is not a full Guest Linux kernel and not CPU instruction emulation. It is a host process running native ARM64 Guest binaries with an interception/translation compatibility layer. It does not create independent kernel scheduling, namespaces, cgroups, credentials or hardware devices. The Guest and host share the host kernel, so every pass-through syscall is a host-kernel operation under the app's actual sandbox and SELinux restrictions.

The path mapper performs lexical normalization and image-root translation. Its own comments and code show special handling for `/proc`, `/sys`, selected host device nodes and optional shared storage. This approach requires a security audit for symlink traversal, directory-FD relative operations, race conditions, mount semantics and path escape; lexical normalization alone is not a complete filesystem confinement proof.

### Binder implementation

The runner's Binder front end is included in `run64.c` and `bclient.c`; Guest processes communicate with a userspace `binderd64` over per-thread Unix `SOCK_SEQPACKET` connections. The daemon maintains process/thread records, Binder nodes, references, transaction stacks, transaction buffers, looper bookkeeping, death notifications and freeze notifications. The client translates Guest `/dev/binder` ioctl-style operations into the private protocol.

This is a meaningful userspace Binder compatibility implementation, not merely a generic RPC wrapper. However, the custom protocol is private and the implementation must be audited for transaction object relocation, offsets, FD passing, buffer lifetime, reference races, protocol validation, maximum sizes, malformed messages and compatibility across Binder ABI versions. Binder/hwbinder/vndbinder socket separation and service manager behavior require separate review.

### Graphics bridge

The Guest GL driver encodes GLES commands into a per-drawing-thread Unix socket stream. The Host side creates real EGL/GLES contexts and replays the stream on the phone GPU. Guest contexts are selectively bridged; SwiftShader remains in use for other contexts including compositor/window-toolkit paths according to the driver policy. Host-side source describes guest windows as framebuffer objects and reads/copies completed frames into presentation buffers.

This is evidence of a concrete GLES command bridge, not evidence of direct Guest gralloc buffer import or a universal zero-copy path. The current bridge must be checked for protocol versioning, resource IDs, context/share-group isolation, buffer transfer, frame copy/readback cost, fences, surface lifecycle, host GPU capability negotiation and concurrent Guest sessions. The source's global host window state also requires scrutiny before assuming multiple independent Activity sessions.

### SELinux in AEmulator-Plus

The Plus tree includes a dedicated `aemuseld` daemon and aemusel library interfaces. The daemon can load binary policy or compile CIL, expose a Guest-visible selinuxfs-like tree and track policy generation. This is a Guest userspace SELinux compatibility service. It does not replace Android host SELinux and does not grant the Guest process host capabilities or permission to bypass the app sandbox.

## Important limits and risks

1. **seccomp/SIGSYS availability:** The implementation depends on host-kernel seccomp support and the process being permitted to install the relevant filter. Android kernel configuration, SELinux policy, app target SDK and seccomp restrictions must be tested on real devices. Do not assume every syscall can be trapped or every notification action is available.
2. **Thread/process semantics:** A single host process model and host kernel threads do not automatically reproduce every Guest PID/TID, fork/clone, signal, robust futex, wait, ptrace, namespace or process-death behavior.
3. **Credential virtualization:** Guest UID/GID values are synthesized; they are not host root or host credentials. Host DAC/SELinux checks remain in force.
4. **Filesystem confinement:** Path rewriting is not sufficient by itself. Symlinks, openat dirfds, procfs magic links, mount operations and race-free containment need a formal threat model and tests.
5. **Binder protocol:** Custom Binder emulation is a major implementation, security and compatibility surface. It must not be described as complete without versioned differential tests.
6. **Graphics:** GLES command replay can be costly and may include readback/copy paths. It is not equivalent to a fully virtualized Android Composer/Gralloc stack.
7. **Guest release matrix:** Versioned runner directories are evidence of adaptation work, not proof of booting official GSI releases or complete Android 8–18 compatibility.
8. **Licensing:** Review upstream LICENSE, NOTICE and per-directory provenance before copying, modifying or linking code. The fork's files may carry different origins and obligations.

## Next source review queue

1. Read the full syscall filter construction and SIGSYS dispatch in both runner variants.
2. Trace mmap, clone/thread setup, TLS, signals, futex, execve and ELF entry into Guest Bionic.
3. Trace all Binder ioctl mappings and transaction FD/object relocation.
4. Inspect the Host JNI lifecycle and process launch path.
5. Inspect complete GL protocol operations, buffer/surface path and lifecycle.
6. Compare AEmulator-main versus Plus changes using blob SHA and content diffs.
7. Audit tests, build flags, ABI targets, NDK requirements and native dependencies.
8. Run static analysis and build/test only in a controlled environment; no build execution is claimed in this audit.

## Second-stage execution audit

The first focused execution-path audit is recorded in [09_NATIVE_ARM64_SECCOMP_SIGSYS_AUDIT.md](09_NATIVE_ARM64_SECCOMP_SIGSYS_AUDIT.md). It inspects the Plus runner's BPF filter construction, IP-based runner/Guest distinction, syscall trap set, filter installation, SIGSYS register dispatch, private handler stack pool, signal-action mediation and initial ELF loader.

Important evidence boundary: the audit confirms mechanisms present in source, not a successful build, real-device run, security proof or Android 8–18 compatibility result. The next source pass is the complete `trap2_base` syscall path, followed by clone/thread/TLS/futex and exec inheritance.


## Third-stage syscall compatibility audit

The complete Plus runner `trap2_base` switch has now been audited by syscall category in [10_GUEST_SYSCALL_COMPATIBILITY_AUDIT.md](10_GUEST_SYSCALL_COMPATIBILITY_AUDIT.md). The audit covers path/FD and metadata translation, Guest UID/GID/capability state, sockets/netlink, memory and kernel feature fallbacks, Binder/ashmem/ION/DMA heap/input ioctl paths, SELinux integration, BPF stand-ins, signal masks and raw errno behavior.

The central architectural conclusion is unchanged: this is a compatibility layer inside a Host process, not a separate Guest kernel or namespace boundary. Several operations intentionally return synthetic success, and ordinary Host syscall pass-through remains subject to the Android app sandbox and Host SELinux. The document records these as risks and proposes explicit ZeroDroid EMULATE/REDIRECT/TRANSLATE/PASS_THROUGH/DENY/UNSUPPORTED policies. No runtime or compatibility test is claimed.


## Fourth-stage process and thread runtime audit

The process/thread review is recorded in [11_GUEST_PROCESS_THREAD_RUNTIME_AUDIT.md](11_GUEST_PROCESS_THREAD_RUNTIME_AUDIT.md). It traces the Plus runner's conditional clone/clone3 trapping, the restricted `kf_fork()` and `kf_clone3()` fallbacks in `native/guest64/kfeat.h`, the MADV_WIPEONFORK range table, native Host thread/TLS/futex/clear-tid/robust-list behavior, PID/TID visibility and SIGSYS signal-stack inheritance.

The key boundary is that ordinary clone/thread and futex lifecycle operations remain Host-kernel behavior; the custom code only provides narrow compatibility fallbacks. It does not create a Guest PID namespace or a general Guest scheduler. The source audit identifies race, page-size, clone-flag, fork-state and signal-stack risks. No build or device test is claimed.


## Fifth-stage exec and ELF lifecycle audit

The complete source-path review is recorded in [12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md](12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md). It traces the Plus runner's execve/execveat traps, runner re-exec, argv/environment reconstruction, FD/CLOEXEC inheritance, ELF64 mapping, PT_INTERP and linker fallback, Guest initial stack/auxv construction, and seccomp persistence via the inherited filter plus the `AEMU64_F` marker.

The main findings are that exec is implemented by re-executing the runner rather than directly replacing the process with a Guest ELF; Plus execveat support is partial; the ELF loader has substantial validation and page-size gaps; and the filter survives Host exec while the marker only suppresses reinstall. The actual `enter_guest` assembly body was not inspected in this pass. No build, device run or compatibility result is claimed.


## Sixth-stage Guest entry assembly and AArch64 ABI audit

The assembly review is recorded in [13_GUEST_ENTRY_ASSEMBLY_ABI_AUDIT.md](13_GUEST_ENTRY_ASSEMBLY_ABI_AUDIT.md). It inspects both baseline and Plus `start.S`: process `_start`, the raw syscall wrapper `sc`, Guest transfer `enter_guest`, and the Plus-only private signal-stack helper `on_stack`. The core entry transfer is unchanged between the snapshots; Plus adds the SIGSYS stack-switch helper.

The review confirms a 16-byte-aligned synthetic Guest SP is constructed by C and installed by assembly, x0–x3/x29/x30 are cleared, and control branches to the loaded entry. The stub does not initialize TPIDR_EL0 and leaves other registers/architectural state unspecified; Bionic linker startup must establish Guest TLS. No final disassembly, build, device execution or ABI validation is claimed.


## Seventh-stage Guest FD lifecycle and close_range audit

The full review is recorded in [14_GUEST_FD_LIFECYCLE_AND_CLOSE_RANGE_AUDIT.md](14_GUEST_FD_LIFECYCLE_AND_CLOSE_RANGE_AUDIT.md). It inspects the Plus `kf_close_range()` fallback, runtime feature probe, close/dup3 dispatch, Binder FD table, per-thread daemon sockets and SCM_RIGHTS handling.

Critical findings: the fallback accepts `CLOSE_RANGE_UNSHARE` without implementing unshare; it caps enumeration at FD 4095; procfs enumeration and fcntl operations race with concurrent FD mutation; errors can be suppressed; and dup/ fcntl duplication bypasses subsystem side-table registration. The runner has multiple numeric-FD side tables rather than one authoritative per-instance registry. No runtime test is claimed.
