# Guest execve / ELF / Dynamic Linker Lifecycle Audit

- Repository: `msmt2018/ZeroVMDroid`
- Branch inspected: `main`
- Scope: AEmulator-Plus ARM64 runner execution replacement, ELF mapping, PT_INTERP, dynamic linker handoff, environment reconstruction, file-descriptor inheritance and seccomp persistence.
- Evidence type: source inspection only. No build, emulator run or real-device test was performed.

## 1. Audited source revisions

| Source | Current blob SHA | Lines |
|---|---|---:|
| `third_party/upstream/AEmulator-Plus-main/native/guest64/37/run64.c` | `e2863bdf4228ffdeaaabe5759897d7445629cc79` | 3,544 |
| `third_party/upstream/AEmulator-main/native/guest64/37/run64.c` | `e63099d39681ccfa52cd8e1d26eed2f097abc6c2` | 1,951 |

The Plus source is the primary target. Baseline is used to identify behavior that was added later. These SHA values identify Git blobs, not commits.

## 2. Execution model: exec is implemented as runner re-entry

The Guest does not use the Host kernel's ordinary `execve` to replace the process image with the Guest ELF. The seccomp filter traps Guest `execve` (AArch64 syscall 221); Plus also traps `execveat` (281). The SIGSYS dispatcher calls `do_exec()`.

The central sequence is:

1. Translate the Guest executable path with `xl()` into the Host path under the imported image root.
2. Check execute access. If the Host `faccessat(X_OK)` returns EACCES, `xok_by_mode()` checks the regular-file execute bits and may allow the custom loader to proceed.
3. Build a new runner argument vector containing the runner path, the original Guest argv[0], translated executable path and remaining arguments.
4. Rebuild the environment, removing all variables whose names begin with `AEMU64_`, then add the runner's internal state variables.
5. Call raw Host `execve(g_self, v, e)`, replacing the current runner process image with the runner itself.
6. The new runner instance reconstructs its Guest state from the internal environment and loads the requested Guest executable.

This is a process-image replacement by re-executing the runner, not a kernel-native Guest ELF exec. If the runner re-exec succeeds, the old address space and runner globals are replaced. If it fails, `do_exec()` logs the failure, unmaps its temporary argv/envp allocation and returns the raw negative syscall result.

The runner's initial usage contract is `aemu64 <argv0> <guest program> [args…]`. On re-entry, the Guest program is carried as runner argument 2, while the requested Guest argv[0] is argument 1.

## 3. execve and execveat coverage

### 3.1 execve

The Plus trap switch maps syscall 221 to:

- path: argument 0;
- argv: argument 1;
- envp: argument 2;
- handler: `do_exec()`.

The path is translated before the Host executable check. Absolute Guest paths are resolved through the image root; a path already represented as a Host path under the root is left as a Host path by the path translator.

The runner checks that the target exists and is executable. The EACCES mode fallback is an implementation-specific policy: the custom loader only needs read access to map the file, so an execute-bit check is bypassed when the file's mode indicates executable. This does not reproduce every kernel `execve` permission, mount `noexec`, credential transition or LSM decision.

### 3.2 execveat

Plus adds a dedicated syscall 281 trap. Its observed behavior is:

- Absolute path: call `do_exec(path, argv, envp)`; `dirfd` is ignored, consistent with absolute-path lookup.
- Empty path plus `AT_EMPTY_PATH`: construct `/proc/self/fd/<dirfd>`, read the symlink target, require an absolute target and call `do_exec()` on that target.
- Relative path with `AT_FDCWD`: call `do_exec()`.
- Relative path with another directory FD: return `-ENOSYS`.

The implementation does not reproduce the full execveat contract. In particular, the source path shown does not implement relative dirfd resolution. The code only explicitly branches on `AT_EMPTY_PATH`; other execveat flag semantics are not separately validated. The FD-based path is converted back to a pathname, so it is not equivalent to executing the already-open file object: unlinked files, anonymous executable memfds, procfs magic-link edge cases and pathname races need dedicated tests. The observed implementation requires the readlink result to be an absolute path.

Baseline AEmulator-main has a trapped `execve` case but no matching `execveat` dispatch case or execveat trap entry in its audited filter. Plus's execveat support is a material compatibility addition; its comment ties it to newer Bionic behavior observed for Android 17.

## 4. Runner argv and environment reconstruction

### 4.1 argv

`do_exec()` constructs runner argv in this order:

- `g_self`: the runner executable;
- caller's `argv[0]` when present, otherwise the requested path;
- translated Host path of the Guest executable;
- caller arguments from index 1 onward;
- terminating null pointer.

The new runner's `aemu_main()` reads the Guest executable from runner argument 2 and the Guest argv[0] from argument 1. The Guest's own initial stack is then rebuilt by the custom loader.

For non-translated 64-bit Guest programs, Plus also rewrites the runner's original kernel argv[0] string in place when it has enough capacity, then uses that Guest-facing value for the Guest initial stack. The source comment explains that Android `Process.setArgV0` and process-name consumers expect a process-like name rather than a runner .so path. The exact correctness of this mutation depends on the original kernel argument string's available storage; the code guards only by comparing string lengths.

For 32-bit and x86 translation paths, the runner builds translator argv, including the translator executable, `-B 0`, `-0`, the Guest argv[0], the Guest program path and remaining arguments. The translator is then loaded as the ELF target; Guest system calls are expected to return through the runner's mediation path.

### 4.2 Environment filtering

The helper `env_is_ours()` classifies every environment entry with the prefix `AEMU64_` as runner-private.

During `do_exec()`:

- all incoming `AEMU64_*` entries are removed;
- ordinary environment entries are copied;
- when a 32-bit process starts a 64-bit ELF, entries in `LD_PRELOAD` matching the `libaemuxattr.` library are removed to avoid loading a 32-bit preload library into a 64-bit linker;
- runner state is reconstructed from globals and exported as fresh `AEMU64_*` entries;
- `AEMU64_F=1` is added to mark that the runner has already installed its seccomp filter.

The state exported by Plus includes the image root, properties backing path, Binder/HwBinder/VndBinder sockets and protocol, virtual UID/GID, TUN state, crash setting, input-device paths, gamepad/keyboard/stylus paths, network debug/DNS settings, translator paths, SELinux daemon socket/mode, shared-storage path and kernel-feature compatibility settings.

This means the internal variables do not leak into the final Guest environment. In `aemu_main()`, the Guest initial stack copies only entries for which `env_is_ours()` is false, with selected synthetic entries added for socket activation, translator uname compatibility and the engine's own library path.

The filtering rule is broad: any caller-provided variable beginning with `AEMU64_` is removed, not merely a fixed allowlist. ZeroDroid should use a namespaced, typed internal launch-state structure rather than a prefix that can collide with legitimate Guest environment variables.

### 4.3 LD_LIBRARY_PATH and AEMU64_LIBPATH

The loader removes incoming `LD_LIBRARY_PATH=` entries before starting the target. The source comment says this is intended to preserve Android linker namespace selection, particularly system/vendor VNDK separation.

For a specific native 64-bit engine service, `AEMU64_LIBPATH` may be converted into a new `LD_LIBRARY_PATH=` entry. That generated entry is placed on the Guest initial stack, while the original `AEMU64_LIBPATH` is filtered out. This is a targeted exception, not a general forwarding of the caller's library search path.

The code's environment array capacity is computed from argv and envp counts plus a fixed allowance for internal variables. This allocation strategy needs boundary testing with very large environment counts and long values; the source does not show explicit aggregate ARG_MAX-equivalent validation before constructing the vector.

## 5. File-descriptor inheritance and CLOEXEC

The runner re-exec uses the Host kernel's ordinary `execve` FD semantics. The audited `do_exec()` does not iterate over all open descriptors or explicitly close all Guest descriptors before re-entry.

Consequently:

- descriptors without `FD_CLOEXEC` survive runner re-exec;
- descriptors with `FD_CLOEXEC` are closed by the Host kernel as part of the runner exec;
- the custom loader's executable-file descriptors are opened with `O_CLOEXEC` and explicitly closed after mapping;
- temporary argv/envp memory is an anonymous mapping in the old image and is replaced on successful exec;
- descriptors created by Binder, sockets, pipes, eventfds, memfds and other subsystems follow their actual Host FD flags and the Host kernel's exec rules.

Plus has a conditional `close_range` compatibility path (syscall 436) through `kf_close_range()` when the Host kernel feature probe says it is missing. This does not mean every exec automatically closes every descriptor: it is a separate Guest-requested syscall path. The exact `CLOSE_RANGE_UNSHARE` and `CLOSE_RANGE_CLOEXEC` semantics must be checked against the helper implementation and tested; this audit does not infer them from the dispatch line alone.

The runner rebuilds socket activation environment variables from `AEMU64_SOCK_*` entries in the incoming environment and creates/binds Host Unix sockets, then emits `ANDROID_SOCKET_<name>=<fd>` into the Guest environment. These are not simply inherited environment strings: the runner creates new descriptors and publishes their numeric values. Existing descriptors referenced by other inherited environment variables are not automatically validated by this code.

**ZeroDroid requirement:** define an FD ownership table per Guest instance and per exec transition. Every FD needs an explicit class (Guest-visible, runtime-internal, daemon channel, graphics transport, storage, diagnostic), inheritance policy, CLOEXEC policy and cleanup owner. Never rely on accidental Host descriptor inheritance for cross-subsystem state.

## 6. ELF loader behavior

### 6.1 Header and program-header handling

The custom `load_elf()`:

1. Opens the target with `O_CLOEXEC`.
2. Reads a fixed ELF64 header.
3. checks ELF magic, ELF class 64-bit, AArch64 machine value 183 and a maximum of 32 program headers;
4. reads program headers into a fixed local array;
5. discovers the lowest/highest PT_LOAD virtual address and an optional PT_INTERP string;
6. page-aligns the mapping range using a fixed 4 KiB page constant;
7. maps a reservation and maps PT_LOAD file-backed segments with `MAP_PRIVATE | MAP_FIXED`;
8. creates anonymous mappings for BSS tails and closes the file descriptor;
9. records load bias, entry point, program-header count and the in-memory program-header address when it can derive one.

For ET_DYN, the reservation is selected without a fixed requested address and the load bias is computed from the returned base. For other ELF types, the requested mapping starts at the aligned lowest virtual address. The implementation does not visibly validate that `e_type` is only ET_EXEC or ET_DYN.

### 6.2 Validation gaps

The source checks are much narrower than a hardened ELF parser. The audited code does not visibly validate all of the following before arithmetic and mapping:

- ELF data encoding, ELF version, `e_ehsize`, `e_phentsize`, supported `e_type`, and all architecture flags;
- program-header table offset/size overflow and file bounds;
- `p_offset` / `p_vaddr` alignment congruence and `p_align` constraints;
- overflow in `p_vaddr + p_memsz`, `p_vaddr + p_filesz`, `p_offset + p_filesz`, and aligned range calculations;
- `p_filesz <= p_memsz`;
- segment overlap, conflicting permissions and valid W^X policy;
- PT_LOAD file ranges beyond EOF and all partial read conditions;
- PT_INTERP uniqueness, non-empty value, exact read success and string validity;
- required PT_PHDR / AT_PHDR availability and consistent mapping;
- return values from every anonymous BSS mapping call.

The program-header reader uses the runner's fixed `struct phdr` size rather than validating `eh.phentsize`. The loader assumes at most 32 entries. It also uses a fixed 4 KiB page size, which is not sufficient evidence for Android devices configured with 16 KiB pages.

Several mapping failures return an error, but the BSS anonymous mmap calls are not checked in the same way as the file-backed mapping calls. The code should not be treated as a production-safe ELF loader without a hardened parser, checked arithmetic, strict segment validation and complete rollback/unmap handling.

### 6.3 ELF class and translator selection

The native loader accepts ELF64 AArch64 (machine 183). Before calling `load_elf()`, Plus inspects the target header and can route:

- 32-bit ELF to the configured 32-bit translator;
- x86-64 ELF to the configured x86-64 translator when detected;
- 64-bit ARM64 ELF through the native path.

A 32-bit target without a configured translator terminates with a diagnostic. The translator itself becomes the ELF loaded by the runner, with the Guest program and arguments passed through translator-specific argv. The comment states that Guest addresses are configured as Host addresses (`-B 0`) for the 32-bit path.

This audit therefore does not establish a general multi-architecture ELF execution engine. It documents the current dispatch and its dependency on externally supplied translator binaries.

## 7. PT_INTERP and dynamic linker handoff

After mapping the main executable, the loader checks `exe.interp`. If present:

1. Translate the interpreter path through `xl()`.
2. Load the interpreter as another ELF image using `load_elf()`.
3. If loading fails, try Android runtime APEX and bootstrap linker alternatives for linker/linker64 names.
4. Set the first entry point to the dynamic linker's entry address.
5. Set `AT_BASE` to the dynamic linker's load bias and `AT_ENTRY` to the main executable's entry.

The fallback list in Plus is:

- 64-bit: `/apex/com.android.runtime/bin/linker64`, then `/system/bin/bootstrap/linker64`;
- 32-bit: `/apex/com.android.runtime/bin/linker`, then `/system/bin/bootstrap/linker`.

The fallback is selected based on the suffix of the executable's PT_INTERP string. It is not a general dynamic-linker discovery mechanism for arbitrary ELF interpreters. The baseline runner fails directly when the specified interpreter cannot be loaded; the APEX/bootstrap fallback is a Plus addition.

The custom loader does not perform dynamic relocation or resolve shared libraries itself. It transfers control to the loaded interpreter, which is expected to perform Android Bionic linker work. This means linker namespace, relocation, RELRO, TLS, GNU properties, symbol versioning, packed relocations and Android-specific linker behavior remain dependent on the actual Guest linker and its compatibility with the synthetic initial process state.

## 8. Guest initial stack and auxv

The runner builds a new initial stack below its current stack frame, aligned to 16 bytes. It writes:

- `argc`;
- argv pointer array and null terminator;
- filtered Guest environment pointer array and null terminator;
- selected synthetic environment entries;
- copied auxiliary-vector key/value pairs and final AT_NULL pair.

Plus rewrites selected auxv values:

| Auxv | Replacement |
|---|---|
| AT_PHDR (3) | main executable's program-header address derived from PT_LOAD |
| AT_PHENT (4) | runner's fixed program-header structure size |
| AT_PHNUM (5) | main executable's program-header count |
| AT_BASE (7) | dynamic linker load bias, or zero without interpreter |
| AT_ENTRY (9) | main executable entry point |
| AT_EXECFN (31) | Guest argv[0] pointer |

Other auxv entries are copied from the runner's original process auxv. This is an important compatibility shortcut: values such as AT_RANDOM, AT_PLATFORM, AT_HWCAP/HWCAP2, AT_PAGESZ, AT_SECURE, AT_UID/EUID/GID/EGID and vDSO-related entries are not comprehensively regenerated in this code path. Their values originate from the Host runner process unless another layer changes them. A Host/Guest mismatch can affect Bionic, ART, linker feature selection, CPU capability dispatch and security-sensitive behavior.

The initial stack is built using the actual runner stack mapping because the source comment says Bionic and ART discover the main stack from its mapping. The stack builder reserves a fixed 256 KiB gap below the current frame and calculates a pointer-array budget with a fixed extra allowance. This needs stress testing for large argv/envp, long strings and stack limits.

The final control transfer is `enter_guest(entry, top)`. The audited C file declares it as non-returning, but this pass did not identify and inspect the assembly definition. Therefore register setup, stack-pointer installation, entry ABI details, branch instruction and any architectural state initialization remain unverified here.

## 9. Seccomp and signal state across runner re-exec

### 9.1 Filter installation and marker

The Plus startup installs SIGSYS handling and other signal wrappers, initializes trampolines, then calls `install_filter()` only when `AEMU64_F` is absent.

`do_exec()` always exports `AEMU64_F=1` into the runner's reconstructed environment. The new runner sees the marker and skips a second filter installation.

The intended behavior is therefore:

- first runner startup: install filter;
- Guest exec trap: re-exec runner with marker;
- new runner startup: restore handler and runtime state, do not add another filter;
- Guest ELF: continue under the inherited Host seccomp filter.

### 9.2 Why this can work

A successful Host `execve` replaces the process image but does not normally discard installed seccomp filters. The filter remains attached to the process across exec, subject to Linux seccomp rules. The marker is therefore a userspace guard against stacking another copy of the runner's filter; it is not the mechanism that preserves the filter.

The filter is installed with no-new-privileges in the audited implementation. The new image must continue to obey the inherited filter. The source uses a runner/Guest instruction-pointer window to distinguish runner-originated syscalls from Guest code, so correctness after re-exec depends on the runner being mapped at the expected image address and the Guest code not being able to execute in the trusted range.

### 9.3 Important failure modes

- If the marker is present but the inherited filter is absent, the new runner skips installation and runs without the expected mediation. The source does not independently verify filter mode or filter identity before trusting the marker.
- If the marker is removed or corrupted, the new runner may attempt to install another filter. Filter stacking can change syscall behavior and may exhaust limits or produce unexpected combined results.
- The marker is an environment string, not a cryptographically or kernel-authenticated state token. It is generated internally by `do_exec()`, but the startup path itself trusts any matching environment variable.
- The filter's instruction-pointer window and runner image mapping must remain invariant across every re-exec and architecture path.
- The new runner reinstalls SIGSYS and fatal signal handlers in the new image. Normal exec signal semantics reset caught dispositions, so this is expected. However, the filter itself survives while signal dispositions are reset; the order of handler reinstallation before Guest entry is critical.
- Seccomp filter inheritance across child processes/threads remains Host-kernel behavior, as documented by the process/thread audit. This audit does not prove coverage for all task creation paths.

**ZeroDroid requirement:** replace the string-only marker with an explicit runtime state handshake backed by a validated process bootstrap contract. On startup, verify seccomp mode and expected runtime capabilities where possible; fail closed if the filter state cannot be established. Test exec loops, nested exec, filter stacking and signal-handler reinstallation.

## 10. Plus versus baseline

| Area | AEmulator-main baseline | AEmulator-Plus |
|---|---|---|
| execve | Trapped and routed to `do_exec()` | Same core path |
| execveat | No corresponding audited trap/dispatch | Traps syscall 281; supports absolute path, AT_FDCWD relative path and limited AT_EMPTY_PATH |
| argv/envp rebuild | Rebuilds runner argv and internal environment | Adds broader state export and 32→64 LD_PRELOAD filtering |
| Internal env filtering | Removes `AEMU64_*` | Same prefix rule, more state fields |
| ELF class | Native ELF64 AArch64 plus 32-bit translator path | Adds x86-64 translator detection and related path |
| PT_INTERP fallback | Fails if requested interpreter cannot load | APEX and bootstrap linker fallback |
| Guest initial stack | Rewrites core auxv entries | Adds socket activation and compatibility environment entries; argv[0] adjustment |
| Seccomp marker | Exports `AEMU64_F=1` and skips reinstall when present | Same mechanism |
| Kernel feature compatibility | Earlier feature set | Adds close_range and other feature helpers |

## 11. ZeroDroid design decisions

1. **Do not copy the current loader as a trusted parser.** Build a hardened ELF64 parser with checked arithmetic, strict bounds, segment overlap and permission validation, page-size discovery and complete rollback.
2. **Make exec a first-class transaction.** Resolve executable identity, validate credentials and access, snapshot argv/envp, stage mappings and state, then commit the new Guest image atomically. Preserve the old image if staging fails, matching expected exec failure behavior.
3. **Implement full execveat semantics or explicitly reject them at the public API boundary.** Relative dirfd, AT_EMPTY_PATH, symlink flags and executable-FD lifetime must not be approximated silently.
4. **Use an FD registry.** Classify descriptors and enforce explicit inherit/CLOEXEC rules across Guest exec. Do not rely on ambient Host descriptor flags.
5. **Use a typed environment contract.** Keep internal runtime state separate from Guest environment and avoid broad prefix collisions.
6. **Regenerate Guest auxv.** Do not blindly inherit Host CPU features, IDs, page size, security state, random pointer or vDSO addresses. Define each value's source and Guest-visible policy.
7. **Validate Guest linker compatibility.** Maintain linker path and ABI matrix by GSI generation, architecture, Bionic release, linker namespace and VNDK configuration.
8. **Verify entry ABI.** Audit the actual `enter_guest` assembly and test stack alignment, registers, TLS and auxv against AArch64 process-entry ABI.
9. **Bind seccomp state to runtime state.** The filter must be proven installed before Guest code starts; environment markers alone are insufficient.
10. **Separate source support from compatibility claims.** No Android 8–18 compatibility should be claimed until official GSI and device matrices pass.

## 12. Required validation gates

| Gate | Required evidence |
|---|---|
| EXEC-01 | execve success/failure, invalid pointers, empty path and permission matrix |
| EXEC-02 | execveat absolute, relative AT_FDCWD, relative dirfd, AT_EMPTY_PATH and all supported flags |
| EXEC-03 | fexecve with normal file, unlinked file, memfd and descriptor replacement race |
| EXEC-04 | argv[0], empty argv, large argv, long strings and ARG_MAX boundary |
| EXEC-05 | environment filtering, duplicate keys, malformed entries, large envp and internal-prefix collision |
| EXEC-06 | FD inheritance with CLOEXEC, dup/dup3, close_range flags, Binder/socket/eventfd/memfd and pipe descriptors |
| ELF-01 | malformed ELF corpus: bad headers, phentsize, phnum, offsets, overflows, overlaps and truncated files |
| ELF-02 | ET_EXEC/ET_DYN, PT_LOAD permissions, BSS and mapping failure rollback |
| ELF-03 | 4 KiB and 16 KiB page-size configurations |
| ELF-04 | PT_INTERP missing, malformed, duplicate, inaccessible and fallback cases |
| ELF-05 | Android linker relocation, namespaces, VNDK, TLS, RELRO, symbol versions and packed relocations |
| AUX-01 | AT_PHDR/PHENT/PHNUM/BASE/ENTRY/EXECFN plus all copied auxv fields |
| AUX-02 | HWCAP/HWCAP2, AT_PAGESZ, AT_RANDOM, AT_SECURE, IDs and vDSO consistency |
| SEC-EXEC-01 | filter mode and identity before/after repeated exec; no duplicate filter stacking |
| SEC-EXEC-02 | exec when marker missing, forged, duplicated or filter installation fails |
| ENTRY-01 | assembly entry ABI, SP alignment, register state, TLS and first instruction |
| PROC-EXEC-01 | exec from multi-threaded process; other thread termination and FD/mapping cleanup |
| GSI-EXEC-01 | official Android 8–18 GSI process startup, zygote, ART, system_server and vendor service exec workloads |

No gate is marked passed by this source audit.

## 13. Source references

- Plus runner `do_exec()`: lines 1254–1358.
- Plus execve/execveat dispatch: lines 2367–2382.
- Plus ELF loader: lines 3223–3268.
- Plus environment parser and runner bootstrap: lines 3270 onward.
- Plus shebang handling and translator selection: lines 3329–3442.
- Plus PT_INTERP and linker fallback: lines 3457–3482.
- Plus signal/filter startup: lines 3484–3499.
- Plus initial stack and auxv: lines 3500–3542.
- Plus seccomp trapped syscall list and execveat entry: lines 3105–3144.
- Baseline execve handler and ELF loader: lines 635 onward, 1,145 onward and 1,686 onward.

## 14. Next review sequence

1. The actual `start.S` implementation of `enter_guest`, `sc`, `_start` and Plus `on_stack` is audited in [13_GUEST_ENTRY_ASSEMBLY_ABI_AUDIT.md](13_GUEST_ENTRY_ASSEMBLY_ABI_AUDIT.md); final disassembly and runtime ABI tests remain pending.
2. The `kf_close_range()`, CLOEXEC, UNSHARE, close/dup3, Binder descriptor and SCM_RIGHTS lifecycle audit is complete in [14_GUEST_FD_LIFECYCLE_AND_CLOSE_RANGE_AUDIT.md](14_GUEST_FD_LIFECYCLE_AND_CLOSE_RANGE_AUDIT.md).
3. Trace the Guest dynamic linker and Bionic startup expectations against official Android GSI releases.
4. Convert the findings into ZeroDroid's hardened exec transaction, ELF parser and runtime-state contracts.
5. Execute the validation matrix on real Android devices; source review alone does not establish runtime compatibility.
