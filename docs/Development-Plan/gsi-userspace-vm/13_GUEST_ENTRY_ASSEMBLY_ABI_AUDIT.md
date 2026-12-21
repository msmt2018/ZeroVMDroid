# Guest Entry Assembly and AArch64 ABI Audit

- Repository: `msmt2018/ZeroVMDroid`
- Branch inspected: `main`
- Scope: AEmulator ARM64 runner entry point, raw syscall wrapper, Guest entry transfer and Plus private SIGSYS stack switch.
- Evidence: source inspection only. No assembly build, disassembly comparison, emulator execution or real-device test was performed.

## 1. Audited source revisions

| File | Blob SHA | Size |
|---|---|---:|
| `third_party/upstream/AEmulator-Plus-main/native/guest64/37/start.S` | `ed6594da42422e10ea1d58e17ea1d52c1122eaae` | 969 bytes |
| `third_party/upstream/AEmulator-main/native/guest64/37/start.S` | `5f6fa7323c70616f613f35feade511595f6483c2` | 587 bytes |
| `third_party/upstream/AEmulator-Plus-main/native/guest64/37/run64.c` | `e2863bdf4228ffdeaaabe5759897d7445629cc79` | 3,544 lines |
| `third_party/upstream/AEmulator-Plus-main/native/guest64/build.sh` | fetched from current main | build configuration |

The two `start.S` files share the same `_start`, `sc` and `enter_guest` implementation. Plus adds `on_stack` for the private SIGSYS handler stack. SHA values are Git blob IDs, not commit IDs.

## 2. Build and image placement contract

The Plus build script compiles `start.S` and `run64.c` into a static, freestanding, no-libc AArch64 ELF shared-object-named artifact:

- target: `aarch64-linux-android26`;
- `-O2 -static -nostdlib -ffreestanding -fno-builtin`;
- `-fno-stack-protector -mno-outline-atomics`;
- `-fno-pic -no-pie`;
- linker image base: `0x2000000000`;
- `-Wl,-z,norelro`;
- no build ID.

The filter uses the high address word and a 4 MiB image span to distinguish runner-originated syscalls from Guest code. `tramp_init()` also allocates executable code inside this allowed address window. The actual runner mapping, linker layout, `_end`, trampoline slot and filter address tests therefore form one coupled contract.

The build script targets API 26 for the runner binary, but this alone does not mean the binary or its syscall mediation is compatible with every Android release. It is an NDK compile target, not a GSI compatibility result.

## 3. `_start`: Host process entry

The assembly sequence is:

1. Clear `x29` and `x30`.
2. Copy the initial process stack pointer from `sp` to `x0`.
3. Call `aemu_main` with `bl`.
4. Execute `brk #1` if `aemu_main` returns.

The runner's C entry receives the original Linux process stack as a pointer. It reads argc, argv, envp and auxv from this stack. This is a freestanding process entry path; it does not use a C runtime startup object.

The entry relies on the kernel-provided initial stack being valid and appropriately aligned. It does not independently validate the stack layout before C code walks it. The `brk` instruction is a fail-stop fallback, not a normal return path.

## 4. `sc`: AArch64 raw syscall wrapper

C signature:

`long sc(long nr, long a, long b, long c, long d, long e, long f)`

Assembly mapping:

| Register | Value before `svc #0` |
|---|---|
| x8 | syscall number (`nr`) |
| x0 | argument `a` |
| x1 | argument `b` |
| x2 | argument `c` |
| x3 | argument `d` |
| x4 | argument `e` |
| x5 | argument `f` |

It issues `svc #0` and returns with the kernel result in `x0`. This matches the AArch64 Linux syscall convention of x8 for the syscall number and x0–x5 for up to six arguments.

The wrapper does not translate negative kernel errno values into libc's `-1` plus `errno` convention. Callers must use the runner's raw negative-result checks. The code is deliberately libc-free.

Review points:
- Call sites must never pass more than six syscall arguments.
- Pointer arguments are raw addresses; the wrapper performs no validation or copying.
- The syscall wrapper is itself inside the runner image window, so the seccomp filter's instruction-pointer bypass applies to these calls. Any accidental call from outside that trusted image window follows Guest filter policy.
- The wrapper is a leaf function and does not create a stack frame. It relies on normal AArch64 caller/callee register rules.

## 5. `enter_guest`: process-entry transfer

C declaration:

`void enter_guest(void *entry, void *sp) __attribute__((noreturn));`

Assembly sequence:

1. Copy the target entry address from `x0` to `x16`.
2. Replace `sp` with the supplied Guest initial stack pointer from `x1`.
3. Clear `x0`, `x1`, `x2`, `x3`.
4. Clear frame pointer `x29` and link register `x30`.
5. Branch to the target using `br x16`.

There is no return path. The Guest dynamic linker or executable starts at the loaded entry address with SP pointing at the synthetic initial process stack.

### 5.1 Stack alignment

The C stack builder calculates the Guest stack pointer using a final `& ~15UL` operation. This gives a 16-byte-aligned SP, matching the AArch64 procedure-call standard's stack alignment requirement at public interfaces and the expected Linux AArch64 process-entry alignment.

The assembly does not independently test alignment, range, mapping permissions or stack bounds. The caller is solely responsible for passing a valid writable stack region. A malformed computed stack pointer would transfer directly into Guest code and likely fault before useful diagnostics.

### 5.2 Initial register state

The routine explicitly clears x0–x3, x29 and x30. It does not clear x4–x15, x17–x28, SIMD/FP registers or processor status state. x16 contains the entry address at the instant of the branch.

For a Linux ELF process entry, the primary process contract is the stack layout and entry address; general-purpose registers other than SP are not a stable application argument channel. Nevertheless, leaving stale runner values in unspecified registers can expose Host runner addresses or data to Guest startup code and complicate deterministic tests.

The current implementation is therefore a minimal transfer stub, not a complete architectural-state sanitizer. The design must distinguish:
- registers architecturally required by the process-entry ABI;
- ABI-reserved platform registers (notably x18 on Android/AArch64);
- caller-saved registers that may be unspecified at ELF entry;
- state that must be cleared for isolation or deterministic diagnostics.

Do not blindly zero x18 without confirming the Android toolchain/platform ABI. AAPCS64 reserves x18 for platform use where applicable; platform conventions take precedence over a generic register wipe.

### 5.3 TLS and thread pointer

`enter_guest` does not write `TPIDR_EL0` or initialize Guest TLS. This is consistent with the loader handing control to the Guest dynamic linker, which is responsible for early Bionic TLS setup before normal Guest code relies on thread-local variables.

The runner source comments that the Guest owns the thread pointer. That is a responsibility boundary, not proof that the transition is correct. The first instructions of each supported Guest linker must be checked to establish when and how TPIDR_EL0 is initialized, and whether any runner-side code executes after Guest ownership begins.

Required checks:
- initial TPIDR_EL0 value at branch;
- linker startup's TLS allocation and TPIDR_EL0 write;
- TLS descriptor and static TLS behavior for the target Bionic release;
- clone child TLS argument propagation and interaction with the Host kernel;
- signal delivery before and after Guest TLS initialization;
- no runner C code accessing compiler-generated TLS after handoff.

### 5.4 PSTATE, FP/SIMD and architectural state

The stub does not explicitly initialize PSTATE, FPCR/FPSR or SIMD registers. User-mode EL0 cannot freely control all privileged PSTATE fields, and the OS establishes the process execution context. However, the current source provides no explicit guarantee for FP/SIMD state or deterministic entry state beyond normal kernel scheduling and context-switch semantics.

The implementation should not add ad-hoc privileged-state manipulation. Instead, define which state is inherited from the Host thread, which is architecturally initialized by the kernel, and which the Guest linker is expected to configure. Validate this with AArch64 test code on supported devices.

## 6. Plus `on_stack`: private signal-handler stack switch

Plus adds:

`void on_stack(int sig, void *info, void *uc, long idx, void *top, void (*fn)(int, void *, void *, long))`

Assembly behavior:

1. Save x29 and x30 on the interrupted thread's current handler stack.
2. Set x29 to the saved-frame address.
3. Replace SP with x4 (`top`).
4. Call x5 (`fn`) with `blr`; x0–x3 carry sig, info, uc and idx.
5. Restore SP from x29.
6. Restore x29 and x30 from the original stack.
7. Return to the C caller.

The callback receives a 16-byte-aligned private stack top. The routine saves the original stack frame before switching, so it can return to the interrupted thread's signal-handler stack after the callback completes.

### 6.1 Connection to the SIGSYS handler

The Plus C path:
- installs SIGSYS with `SA_SIGINFO | SA_NODEFER | SA_ONSTACK`;
- allocates private 128 KiB stacks lazily from a 1,024-slot pool;
- protects the first 4 KiB of each mapping as a guard page;
- switches to a selected private stack using `on_stack`;
- updates the thread alternate signal stack from the private stack in `sigsys_priv`;
- restores the previous alternate stack after callback completion;
- releases the slot with an atomic store.

The private stack switch is therefore not the initial Guest stack transfer. It is a nested signal-handler stack mechanism designed to avoid overflowing small/movable application stacks and to support nested signals while the SIGSYS handler is active.

### 6.2 ABI properties

The assembly uses x29/x30 as its saved return frame. The callback is a normal AArch64 C function and must preserve callee-saved registers according to the platform ABI. The assembly itself does not save x19–x28 or SIMD callee-saved registers; it relies on the callback's compiled ABI compliance.

The new SP is supplied by C and is not checked in assembly. The pool allocator aligns the top to 16 bytes. The guard page catches downward stack growth only when the stack reaches the first page; it does not provide a complete overflow detector for all mapping or callback errors.

### 6.3 Failure and reentrancy risks

- If no slot can be claimed, C falls back to running `sigsys_work` on the original signal stack. This is a deliberate availability fallback, but can reintroduce the stack-overflow failure the pool was designed to prevent.
- The pool has 1,024 slots and spins/yields for bounded rounds before fallback. It is not a hard guarantee that every trapped thread receives a private stack.
- A nested signal can interact with the current thread's alternate stack and slot state. The code attempts to make the private stack visible as the current alt stack before doing work.
- The assembly does not itself mask signals, track ownership or prevent recursive use of the same stack. Correctness depends on the C atomic slot protocol and signal-stack update ordering.
- A callback that does not return will never restore the original SP or release the slot. The current callback path is expected to return after writing the syscall result into the signal frame.
- A callback that corrupts x29 or violates AAPCS64 callee-save rules can break stack restoration.
- The code's use of raw `sigaltstack` and signal-frame offsets remains coupled to Android/Linux ABI details and needs kernel/architecture testing.

## 7. Plus versus baseline

| Assembly feature | Baseline | Plus |
|---|---|---|
| `_start` | Present | Same implementation |
| `sc` raw syscall wrapper | Present | Same implementation |
| `enter_guest` | Present | Same implementation |
| `on_stack` private signal stack switch | Absent | Added |
| SIGSYS `SA_ONSTACK` use | Not in assembly | Enabled by C handler setup |
| Guest entry register clearing | x0–x3, x29, x30 | Same |
| Explicit TLS register setup | None | None |

The core Guest entry assembly did not change between these two snapshots. Plus's major assembly-related addition is the signal-stack helper.

## 8. ZeroDroid implementation requirements

1. **Formalize an EntryState contract.** Pass entry address, stack range, stack pointer, auxv address, architecture, ABI version and TLS initialization policy as explicit validated state.
2. **Validate stack before branching.** Require mapped writable memory, correct alignment, non-overflowing bounds, valid argc/argv/envp/auxv termination and valid pointer targets.
3. **Make register policy explicit.** Specify the exact state of x0–x30, SP, FP/SIMD and platform-reserved registers. Do not rely on accidental runner register contents.
4. **Preserve Android AArch64 ABI rules.** Treat x18 as platform-reserved where required; do not zero or repurpose it without toolchain/platform evidence.
5. **Define TLS handoff.** Confirm Bionic linker initialization for each supported release and guarantee no runner TLS access after Guest ownership starts.
6. **Keep the transfer non-returning.** A return from Guest entry is fatal and must never resume runner C code with an invalid stack.
7. **Separate signal stack switching from Guest entry.** Implement signal-stack helpers with explicit nesting, ownership, overflow and exhaustion behavior.
8. **Audit compiler output.** Inspect the final linked disassembly, not only source assembly, and verify linker placement, symbol visibility, branch targets and the seccomp trusted window.
9. **Test all supported page sizes.** The private stack guard and trampoline alignment must be validated on 4 KiB, 16 KiB and any supported 64 KiB page configuration.
10. **Treat source audit as incomplete until runtime tests pass.** Assembly inspection cannot establish correct behavior across Android kernels and Bionic releases.

## 9. Required validation gates

| Gate | Required evidence |
|---|---|
| ENTRY-ASM-01 | Disassemble final runner and verify exact `_start`, `sc`, `enter_guest`, `on_stack` instructions |
| ENTRY-ASM-02 | Confirm runner image base, `_end`, trampoline mapping and 4 MiB seccomp IP window |
| ENTRY-ASM-03 | Assert SP alignment and valid writable mapping at Guest entry |
| ENTRY-ASM-04 | Verify initial stack argc/argv/envp/auxv layout with an ELF probe |
| ENTRY-ASM-05 | Capture x0–x30, SP, TPIDR_EL0 and FP/SIMD state at first Guest instruction |
| ENTRY-ASM-06 | Verify Bionic linker initializes TPIDR_EL0 before TLS-dependent code |
| ENTRY-ASM-07 | Test x18/platform register behavior with Android NDK-built probes |
| ENTRY-ASM-08 | Test entry and linker startup on 4 KiB, 16 KiB and supported 64 KiB page devices |
| SIG-ASM-01 | Stress private stack switch with nested SIGSYS and ordinary signals |
| SIG-ASM-02 | Test slot exhaustion, mmap failure, guard-page overflow and callback fault |
| SIG-ASM-03 | Verify callee-saved GPR/SIMD state and exact original SP restoration |
| SIG-ASM-04 | Verify alternate signal stack restoration and concurrent thread ownership |
| GSI-ENTRY-01 | Run linker, zygote, ART and system_server startup probes across official Android 8–18 GSI |

No gate is marked passed by this source audit.

## 10. Source references

- Plus assembly: `native/guest64/37/start.S`, complete 39-line file.
- Baseline assembly: `native/guest64/37/start.S`, complete 25-line file.
- Plus raw syscall declaration: `run64.c` line 20 and syscall macros near file start.
- Plus trampoline initialization: `run64.c` around lines 1696 onward.
- Plus private stack assembly declaration and caller: `run64.c` around lines 3048–3089.
- Plus Guest transfer call: `run64.c` final line 3542.
- Plus build flags and image base: `native/guest64/build.sh`.

## 11. Next review sequence

1. The `kf_close_range()`, CLOEXEC, UNSHARE, close/dup3, Binder descriptor and SCM_RIGHTS lifecycle audit is complete in [14_GUEST_FD_LIFECYCLE_AND_CLOSE_RANGE_AUDIT.md](14_GUEST_FD_LIFECYCLE_AND_CLOSE_RANGE_AUDIT.md).
2. Trace the Guest dynamic linker and Bionic startup requirements against official Android 8–18 GSI releases.
3. Define ZeroDroid EntryState, Guest TLS handoff, signal-stack and per-instance FD registry contracts before implementing a new native engine.
4. Validate final linked disassembly and execute the entry/signal/FD test matrix on real Android devices.
