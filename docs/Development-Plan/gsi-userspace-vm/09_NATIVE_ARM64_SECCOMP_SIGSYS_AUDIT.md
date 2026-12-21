# Native ARM64 Seccomp / SIGSYS Source Audit

## 1. Audit identity and evidence

This audit is based on the imported repository source at:

- Plus: `third_party/upstream/AEmulator-Plus-main/native/guest64/37/run64.c`
- Plus blob at audit time: `e2863bdf4228ffdeaaabe5759897d7445629cc79`
- Baseline: `third_party/upstream/AEmulator-main/native/guest64/37/run64.c`
- Baseline blob at audit time: `e63099d39681ccfa52cd8e1d26eed2f097abc6c2`

The Plus runner contains 3,544 lines; the baseline runner contains 1,951 lines. This is a source inspection, not a build, runtime, security certification or real-device compatibility result. Source line references below refer to the Plus file revision identified above and should be refreshed if the imported snapshot changes.

## 2. Execution model confirmed by source

The runner executes ARM64 Guest ELF code natively on an ARM64 Host process. It keeps the Guest ELF's interpreter/Bionic environment and redirects selected Guest-visible kernel operations through a seccomp filter and SIGSYS handler. The runner's own code is linked into a reserved address window; the filter distinguishes syscalls originating in that window from Guest code.

This is not a separate Guest kernel. Untrapped calls still execute against the Host kernel under the actual Android app UID, SELinux domain and sandbox. The design is a syscall compatibility layer, not a complete kernel virtualization boundary.

## 3. Seccomp filter construction

Relevant source: Plus `run64.c`, approximately lines 3094–3217.

### 3.1 Filter format and dispatch

The runner builds classic BPF instructions in a local `struct bpf` array. The instruction macros encode load, equality, bit-test, greater-or-equal and return operations. The two terminal actions used by the normal filter are:

- `ALLOW = 0x7fff0000`
- `TRAP = 0x00030000` (SECCOMP_RET_TRAP)

The filter first checks the syscall architecture against `0xC00000B7` (AArch64 audit architecture). It then reads the instruction pointer and allows calls whose IP falls in the runner's reserved image window. Calls outside that window are classified by syscall number and selected argument fields.

The filter is therefore not a simple syscall-number denylist. It uses both syscall identity and call-site address to distinguish trusted runner operations from Guest-originated calls.

### 3.2 Guest calls trapped

The explicit trapped set includes filesystem and path operations, identity/capability operations, selected socket operations, exec, ioctl, xattrs, mount-related calls and other compatibility-sensitive operations. Additional entries cover newer calls and Android-version regressions, including:

- `statx`, `renameat2`, `faccessat2`, `fchmodat2`
- `execveat`
- `memfd_create`, `bpf`
- `getdents64` when the virtual mount layer is active
- `epoll_ctl`, `ppoll`, resource-limit and memory-lock operations
- `seccomp` and selected `prctl` operations

The set is conditional in places: kernel feature probes and runtime state alter which instructions are emitted. For example, `clone3` and `close_range` are trapped only when the detected Host kernel lacks the corresponding feature; SELinux-related descriptor handling is added when the Guest SELinux bridge is active.

### 3.3 Conditional mmap and signal policy

The filter treats `mmap` separately. It checks protection flags, mapping flags and file descriptors, including special handling for read-only file mappings and writable shared mappings. This is intended to preserve selected Binder/shared-memory mappings while trapping mappings that require compatibility translation.

The `rt_sigprocmask` path is conditional on the operation and mask, and `prctl` traps selected capability and seccomp-related options. `madvise` traps selected advice values, with additional clone handling when the Host kernel lacks wipe-on-fork support.

When trace-all mode is enabled, most otherwise permitted calls are trapped for diagnostics, while operations that cannot safely be re-entered through the handler (such as thread/process creation, signal return and unmapping) retain special allow rules.

### 3.4 Filter installation

The runner installs the SIGSYS handler before installing the filter. It then invokes:

1. `prctl(PR_SET_NO_NEW_PRIVS, 1)`
2. `prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog)`

A failed filter installation terminates the runner with a diagnostic. The filter is skipped when the runner's `AEMU64_F` environment variable is present.

The source does not show a `seccomp(..., SECCOMP_FILTER_FLAG_TSYNC, ...)` installation path. The current startup ordering installs the filter in the runner thread before entering Guest code; this should not be generalized into a claim that arbitrary already-existing threads are synchronized.

## 4. SIGSYS dispatch and handler stack

Relevant source: Plus `run64.c`, approximately lines 3019–3092 and 3068–3075.

The SIGSYS handler reads the ARM64 register context from the signal ucontext, takes the syscall number from register x8 and arguments from x0–x5, invokes the compatibility dispatcher, and writes the result into x0 before returning through the signal frame.

The dispatch chain is:

`on_sigsys → sigsys_work → trap → trap2 → trap2_base`

The Plus revision installs SIGSYS with `SA_SIGINFO | SA_NODEFER | SA_ONSTACK`. It also unblocks SIGSYS explicitly. The baseline AEmulator runner installs SIGSYS with `SA_SIGINFO | SA_NODEFER` and does not show the Plus private-stack mechanism in the corresponding handler path. This is a concrete Plus delta.

### 4.1 Private stack pool

The Plus runner allocates private 128 KiB handler stacks lazily from a fixed 1,024-slot table. Each mapping reserves a guard page at its beginning. An atomic busy flag claims a slot; the handler switches to the private stack, temporarily replaces the thread alternate signal stack, performs syscall dispatch, restores the prior alternate stack and releases the slot.

The source comments explain the motivation: a normal 16 KiB alternate signal stack may be too small for the signal frame plus deeply nested Binder and syscall-handler frames, and Guest code may use small or movable stacks.

If no slot can be obtained, the handler falls back to running `sigsys_work` on the current signal stack. That fallback avoids an unconditional hang but weakens the stack-safety guarantee under exhaustion or allocation failure. The slot pool is fixed-size and the source does not demonstrate a stress-test result for more than 1,024 simultaneous trapped calls.

### 4.2 Signal virtualization

The runner intercepts Guest `rt_sigaction` requests. It prevents Guest code from replacing the SIGSYS handler, removes SIGSYS from masks where necessary, and wraps selected fatal-signal handlers through a relay. The 32-bit translator path has an additional relay that clears the SIGSYS bit from the restored signal mask.

These are delicate ABI and signal-frame operations. The implementation is coupled to Linux/Android signal structure layouts and the exact ARM64 ucontext/register offsets used by the runner. They require per-kernel, per-ABI tests rather than assumptions based only on Android API level.

## 5. Initial Guest ELF loader and handoff

Relevant source: Plus `run64.c`, approximately lines 3219–3267 and 3425–3542.

The loader reads an ELF header and up to 32 program headers, checks the ELF magic, 64-bit class and AArch64 machine value, maps PT_LOAD segments and reads PT_INTERP. It separately loads the interpreter, with fallback paths for Android runtime APEX and bootstrap linker locations. It constructs a Guest initial stack containing argc, argv, environment and auxv, updates selected auxv values, and transfers control using `enter_guest`.

This is a minimal custom ELF loader, not a general-purpose hardened ELF implementation. The inspected validation is narrower than a complete hostile-input parser: additional validation is needed for endianness, ELF type, header/program-header bounds, arithmetic overflow, segment alignment and overlap, interpreter string validity, mapping failures and protection policy. The source must also be traced through the actual `execve` compatibility path to establish how subsequent Guest process images are launched and how the seccomp filter survives that transition.

## 6. Confirmed strengths

1. The filter differentiates runner-originated and Guest-originated syscalls using the instruction pointer window.
2. The trapped syscall set has been extended for concrete Android/Bionic version regressions rather than being limited to an old static list.
3. Kernel feature detection influences selected filter rules.
4. The SIGSYS handler uses an explicit register-context dispatch path.
5. The Plus revision adds a private handler stack pool and alternate-stack switching to address deep handler frames and small Guest stacks.
6. The Guest ELF and its interpreter are loaded separately, and the runner builds a Guest-visible initial stack and auxv.

These findings establish implementation mechanisms, not complete Android compatibility.

## 7. Risks and unresolved questions for ZeroDroid

### 7.1 Security boundary

- The filter's IP-based trust rule must be checked against the exact linker layout, executable mappings, trampolines, JIT regions and any Guest ability to map executable pages inside the trusted address window.
- A syscall made from a trusted runner address is passed through to the Host kernel. Every such call must be audited for Guest-controlled arguments and pointers.
- The filter's default path allows many calls. The complete syscall surface and argument-sensitive branches must be enumerated before claiming confinement.
- Seccomp filter installation and SIGSYS delivery must be tested on supported Android kernels, target SDKs and SELinux domains. A successful desktop Linux test is not sufficient.
- Path translation and FD-relative operations need independent containment proofs; seccomp trapping alone does not establish filesystem isolation.

### 7.2 Signal safety and concurrency

- The handler performs substantial work, including memory operations, socket/Binder operations, locks/atomics and scheduling. It must be audited for reentrancy, deadlock and async-signal-safety assumptions.
- Nested SIGSYS and other signals can interact with temporary alternate-stack replacement.
- Stack-slot exhaustion, lazy allocation failure, guard-page faults and thread exit while a handler is active need deterministic behavior.
- Fixed-size tables and busy-wait/yield loops need saturation and fairness tests.
- The source's ucontext offsets and signal ABI assumptions must be validated for all supported 64-bit Android kernels and the 32-bit translator path.

### 7.3 Thread and process inheritance

- Determine exactly when filters are inherited across clone/fork/exec and whether all Guest threads share the expected handler state.
- Trace clone flags, child stack setup, TLS, clear-tid, robust-list and signal-mask behavior.
- Verify that any thread that can issue trapped syscalls has a valid handler stack and initialized per-thread state.
- Establish how fork-style clone and process replacement interact with global tables, Binder sockets and signal-stack mappings.

### 7.4 Loader and execution

- Validate malformed ELF input and all mapping failure paths.
- Trace PT_INTERP and linker fallback behavior for each official GSI generation.
- Verify page-size assumptions, including 4 KiB, 16 KiB and any supported larger page configurations.
- Confirm the initial stack and auxv layout against Guest Bionic and linker expectations.
- Trace the full `execve`/ `execveat` path, including argv[0], environment filtering, FD inheritance and runner re-entry.

## 8. Required ZeroDroid validation gates

| Gate | Required evidence |
|---|---|
| SEC-01 | BPF instruction decoder/test verifies every branch target and action |
| SEC-02 | Architecture mismatch and out-of-window IP tests |
| SEC-03 | Per-syscall allow/trap/errno differential test matrix |
| SEC-04 | Guest cannot use runner trusted window to pass unsafe Host operations |
| SEC-05 | Filter installation failure and unsupported-kernel behavior |
| SIG-01 | Nested SIGSYS, nested ordinary signal and signal-mask tests |
| SIG-02 | Alternate-stack absent, custom, exhausted and allocation-failure tests |
| SIG-03 | High-concurrency trapped syscall stress above pool capacity |
| SIG-04 | Thread exit, clone and exec during/after trapped operations |
| ELF-01 | Malformed ELF, overflow, overlap and invalid PT_INTERP corpus |
| ELF-02 | Android 8–18 official GSI linker/ELF startup matrix |
| ELF-03 | 4 KiB/16 KiB page-size mapping tests |
| PROC-01 | clone/fork/vfork/exec inheritance and process identity tests |
| DEV-01 | Real-device matrix across Android versions, kernel families and SELinux configurations |

No gate above is marked passed by this source audit.

## 9. Next source-review sequence

1. The syscall compatibility review is complete in [10_GUEST_SYSCALL_COMPATIBILITY_AUDIT.md](10_GUEST_SYSCALL_COMPATIBILITY_AUDIT.md).
2. The process/thread runtime review is complete in [11_GUEST_PROCESS_THREAD_RUNTIME_AUDIT.md](11_GUEST_PROCESS_THREAD_RUNTIME_AUDIT.md).
3. The execve/execveat, runner re-exec, ELF loader, PT_INTERP, FD inheritance and seccomp persistence review is complete in [12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md](12_GUEST_EXEC_ELF_LIFECYCLE_AUDIT.md).
4. The actual `start.S` implementation of `enter_guest`, `sc`, `_start` and Plus `on_stack` has been inspected in [13_GUEST_ENTRY_ASSEMBLY_ABI_AUDIT.md](13_GUEST_ENTRY_ASSEMBLY_ABI_AUDIT.md); final disassembly and device ABI tests remain pending.
5. Compare remaining Plus and baseline native subsystems at function and behavior level, not only file length.
6. Build and execute the syscall/process/exec/entry test matrix on real Android devices; source inspection alone cannot establish compatibility.
