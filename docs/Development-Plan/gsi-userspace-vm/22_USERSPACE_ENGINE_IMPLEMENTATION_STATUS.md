# Userspace Kernel Engine — Implementation Status

## Product classification

The `userspace-engine/` directory is the native implementation of the
ZeroDroid Userspace Kernel Engine. It is an application-process runtime that
shares the Android Host Linux kernel. It is not a Linux kernel image, a GKI
build, a hypervisor, or a complete Android Guest implementation.

AEmulator is a technical reference only. ZeroDroid owns the implementation,
module boundaries, resource lifetime and compatibility contracts. The first
source batch establishes runtime/FD foundations, Guest memory ownership,
ELF64 loading and the ARM64 ABI data contract.

## Implemented source files

| Path | Implemented contract | State |
|---|---|---|
| `userspace-engine/CMakeLists.txt` | Standalone C++17 static library and CTest target | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/engine_types.h` | Instance, FD, syscall and error types | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_fd_table.h` | Per-instance Guest FD API | SOURCE-WRITTEN |
| `userspace-engine/src/guest_fd_table.cpp` | Host FD ownership, duplicate, lookup and cleanup | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_file_reader.h` | Bounded Guest VFS file-reader interface for interpreter loading | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_property_reader.h` | Instance-scoped Guest Android property reader; no Host property fallback | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_property_area.h` | Bounded per-Guest property store, atomic batches, snapshots and GuestPropertyReader implementation | SOURCE-WRITTEN |
| `userspace-engine/src/guest_property_area.cpp` | Thread-safe property reads, transactional writes, limits, read-only `ro.*` initialization and serial snapshots | SOURCE-WRITTEN |
| `userspace-engine/tests/guest_property_tests.cpp` | Property validation, atomicity, capacity, VM isolation and concurrent writer tests | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_property_area_image.h` | Owned immutable Bionic `prop_area` image snapshot and `GuestPropertyReader` contract | SOURCE-WRITTEN |
| `userspace-engine/src/guest_property_area_image.cpp` | Bounded current-layout header/trie/record parser, cycle/BST/resource validation and sorted property lookup | SOURCE-WRITTEN |
| `userspace-engine/tests/guest_property_area_image_tests.cpp` | Synthetic Bionic binary area fixtures and malformed offset/record/trie rejection tests | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_property_service_protocol.h` | Bionic property set v1/v2 wire contracts, bounded frame limits and version selection | SOURCE-WRITTEN |
| `userspace-engine/src/guest_property_service_protocol.cpp` | Fixed-width legacy and length-prefixed v2 encoding/decoding with malformed-frame rejection | SOURCE-WRITTEN |
| `userspace-engine/tests/guest_property_service_protocol_tests.cpp` | v1/v2 framing, compatibility selection, malformed input, limits and client lifecycle tests | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_property_service_client.h` | VM-scoped injected socket transport and GuestPropertyReader facade | SOURCE-WRITTEN |
| `userspace-engine/src/guest_property_service_client.cpp` | Property set transactions, service error mapping and idempotent close lifecycle | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_process.h` | Process state, snapshot, transactional exec and interpreter ownership API | SOURCE-WRITTEN |
| `userspace-engine/src/guest_process.cpp` | Candidate executable/interpreter load, bounded PT_INTERP path validation, rollback and disabled execution gate | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_initial_stack.h` | Bounded argv/envp/auxv initial-stack contract | SOURCE-WRITTEN |
| `userspace-engine/src/guest_initial_stack.cpp` | 16-byte aligned stack layout and OS-random AT_RANDOM | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_linker.h` | Dynamic metadata and symbol resolver contract | SOURCE-WRITTEN |
| `userspace-engine/src/guest_linker.cpp` | Overflow-checked dynamic addresses, readable/writable PT_LOAD enforcement, bounded SysV hash/symbol lookup, REL/RELR rejection, staged AArch64 RELA relocation with overlap checks | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_object_graph.h` | Bounded object graph, dependency indices, resource limits and configured Guest library search paths | SOURCE-WRITTEN |
| `userspace-engine/src/guest_object_graph.cpp` | Recursive DT_NEEDED loading, path confinement, object de-duplication, cycle termination and candidate-graph rollback | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/runtime_instance.h` | Runtime configuration and lifecycle API | SOURCE-WRITTEN |
| `userspace-engine/src/runtime_instance.cpp` | Runtime state transitions and FD cleanup | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/syscall_dispatcher.h` | Explicit Guest syscall handler registry | SOURCE-WRITTEN |
| `userspace-engine/src/syscall_dispatcher.cpp` | Fail-closed dispatch for unregistered syscall numbers | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_memory.h` | Move-only Guest memory mapping and bounded access API | SOURCE-WRITTEN |
| `userspace-engine/src/guest_memory.cpp` | mmap/mprotect/munmap RAII implementation | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_elf_loader.h` | ELF load options and loaded-image contract | SOURCE-WRITTEN |
| `userspace-engine/src/guest_elf_loader.cpp` | ELF64 validation, ET_DYN PT_LOAD mapping, BSS zeroing, PT_INTERP and PHDR discovery | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_arm64_abi.h` | ARM64 register and initial-stack data contracts | SOURCE-WRITTEN |
| `userspace-engine/src/guest_arm64_abi.cpp` | Host AArch64 capability gate and entry alignment validation | SOURCE-WRITTEN |
| `userspace-engine/tests/engine_tests.cpp` | Runtime, FD, memory, synthetic ELF and ABI-gate tests | SOURCE-WRITTEN |
| `userspace-engine/README.md` | Build and execution-boundary documentation | SOURCE-WRITTEN |

SOURCE-WRITTEN means the source is committed. It does not mean the build or
tests passed. The GitHub Actions run linked below must finish successfully
before promoting the code to COMPILED or UNIT-TESTED.

## ELF loader scope and explicit limits

The current loader accepts ELF64, little-endian, position-independent
`ET_DYN` images, validates AArch64 machine type by default, checks program
header and segment bounds, rejects malformed alignment and optionally rejects
writable-executable pages. It maps PT_LOAD segments into one anonymous Host
mapping, leaves unmapped gaps inaccessible, relies on zero-initialized memory
for BSS, extracts PT_INTERP and discovers the loaded program-header address.

It does not yet:
- map fixed-address `ET_EXEC` images;
- support extended `PN_XNUM` program-header counts;
- load the PT_INTERP executable;
- load and execute the PT_INTERP executable;
- implement TLS relocations, RELRO, Android linker namespaces, APEX namespace policy or Bionic symbol-version resolution;
- construct the complete Android/Bionic initial stack contract, including platform-specific auxv policy;
- implement the Guest dynamic linker or Bionic runtime;
- enter the ELF entry point.

The GuestProcess implementation builds candidate executable and optional PT_INTERP object graphs through the injected bounded GuestFileReader. It loads bounded DT_NEEDED dependency graphs, de-duplicates resolved Guest paths, terminates dependency cycles by object identity, resolves symbols across the executable graph and interpreter graph, relocates each candidate object, and commits the candidate image only after all graph relocations and initial-stack construction succeed. A failed replacement restores the prior process state and keeps the previous image. `start()` remains fail-closed and does not enter Guest code.

The ARM64 ABI type and Host architecture gate do not execute Guest instructions.
No trampoline is enabled. That remains gated on a complete signal/syscall
boundary, guest stack construction, register transition, fault handling and
process cleanup.

## Current limitations

This engine does not yet:
- parse Android GSI ZIP artifacts or Android sparse images;
- read ext4 or EROFS filesystems;
- provide a read-only Guest image VFS or per-instance writable overlay;
- install seccomp filters or handle SIGSYS;
- implement the complete ARM64 syscall ABI;
- implement clone, futex, signals, process wait/exit or Guest TLS;
- implement Binder UAPI, Binder transactions or Android service manager;
- implement property service, init, APEX, Zygote or SystemServer;
- provide virtual HALs or a complete Android boot sequence;
- transport Guest graphics buffers/fences to Activity surfaces;
- establish a security boundary equivalent to a kernel VM.

The syscall dispatcher is only an internal registration and invocation
contract. It does not trap Host syscalls. Unregistered Guest syscalls fail closed.

## AEmulator-derived development order

| AEmulator research area | ZeroDroid implementation target |
|---|---|
| GSI/archive handling | `gsi-artifact`, `gsi-container`, `gsi-sparse`, filesystem readers |
| ARM64 runner and entry | `engine-native-arm64` |
| ELF loader and exec | `engine-elf`, `engine-linker` |
| seccomp/SIGSYS | `engine-signal`, `engine-syscall` |
| process/thread lifecycle | `engine-process`, `engine-thread` |
| FD and close_range behavior | `engine-fd` |
| Binder client/daemon | `android-binder-uapi`, `android-binder-protocol`, `android-binder-daemon` |
| GL bridge and buffer transport | `graphics-guest`, `graphics-host`, `graphics-buffer`, `graphics-sync`, `graphics-transport` |
| Android init/property/SELinux | `android-init`, `android-properties`, `android-selinux`, `android-hal-compat` |

P09–P14 remain source-level AEmulator research evidence, not runtime proof.
Each ZeroDroid subsystem must be independently specified, implemented and
tested.

## Next implementation gates

1. Complete Linux Debug/Release CI and add Android NDK compile coverage.
2. Add Guest memory mapping registry, reserved address-space policy, guard pages,
   mapping ownership and safe access/protection tracking.
3. Extend ELF support with ET_EXEC policy, segment overlap analysis, alignment
   requirements, RELRO and robust PHDR/auxv generation.
4. Implement a bounded Guest file reader over read-only GSI image readers.
5. Complete dynamic linker semantics: symbol versioning, GNU unique semantics,
   Android linker namespaces, RELRO and Bionic compatibility. Bounded DT_NEEDED
   graph loading and graph-scoped GNU/SysV symbol lookup are implemented.
6. Expand object-graph semantics and tests for versioned symbol resolution,
   namespace-specific search scopes and graph-wide relocation protection.
7. Build a guarded ARM64 trampoline only after syscall/signal mediation is
   implemented; never jump into Guest code before that gate.
8. Implement process/thread/TLS/futex/signal semantics and the syscall ABI table.
9. Implement seccomp/SIGSYS capture with an audited per-syscall policy.
10. Implement Binder as an independent protocol/runtime subsystem.
11. Implement Android init, properties, APEX, virtual HAL and Guest boot.
12. Implement graphics buffer/fence transport and Activity presentation.
13. Qualify each Android GSI version independently.

## Verification record

| Evidence | Result |
|---|---|
| GitHub source writes | Committed to main |
| GitHub Actions run 16 | SUCCESS; Linux CI completed |
| GitHub Actions run 21 (commit ccccae280f6d11f94ebd7244e5bc1987fb97875e) | SUCCESS; Linux Debug/Release and CTest passed |
| Guest linker source changes | SOURCE-WRITTEN; hardened dynamic address arithmetic, readable/writable PT_LOAD enforcement, bounded symbol table reads, explicit REL/RELR and Android packed relocation rejection, staged writes and overlap rejection; Runs 50833596938, 50833575720 SUCCESS |
| Guest process lifecycle | SOURCE-WRITTEN; transactional executable/interpreter image replacement, bounded PT_INTERP reader, parent-traversal path rejection and fail-closed execution gate; Run 50833415534 SUCCESS |
| Guest object graph | SOURCE-WRITTEN; bounded DT_NEEDED DFS, configured library paths, path validation, de-duplication, cycle termination, per-object/total/depth/object-count limits and candidate rollback; API/loader CI SUCCESS, test run 50840655949 failed on helper declaration order and later declaration fix run 50840679121 SUCCESS |
| Guest initial-stack changes (Run 21) | SUCCESS; Linux Debug/Release and CTest passed |
| Guest Process baseline (Run 50831782227, commit 14bceb4b) | SUCCESS; Linux Debug/Release and CTest passed |
| Local Linux build | Not performed |
| Android NDK build | Not performed |
| Android device execution | Not performed |
| GSI boot | Not performed |

## Status vocabulary

- DESIGN: contract documented.
- SOURCE-WRITTEN: source exists in the repository.
- COMPILED: build completed on a named toolchain.
- UNIT-TESTED: tests passed on a named environment.
- DEVICE-TESTED: executed on a named Android device/build.
- QUALIFIED: passed the release acceptance matrix.

Do not promote a file or subsystem to a later state without recorded evidence.


### GNU Hash and process integration update

- `GuestElfDynamicInfo` now exposes `gnu_hash` and bounded `symbol_count`.
- `GuestLinker::inspect()` validates SysV/GNU hash metadata and the dynamic symbol-table extent before relocation.
- `GuestProcess::Image` owns executable and optional interpreter dependency graphs.
- `GuestProcess::exec()` now loads dependency graphs through `GuestFileReader`, rejects nested `PT_INTERP`, relocates candidate objects, and commits the graph transactionally.
- The optional external `GuestSymbolResolver` is the final fallback after executable and interpreter graph scopes. Graph-scoped GNU/SysV hash lookup and strong-over-weak precedence are implemented. Symbol versions, GNU unique semantics, Android linker namespaces and full Bionic resolution remain pending.
- The GNU hash fixture and GuestProcess graph integration tests have been added. Latest CI runs are pending; the earlier object-graph test run `50840655949` failed because its helper declaration was missing in that commit. The declaration correction run `50840679121` succeeded.


### Graph-scoped symbol resolution update

- `GuestLinker::resolve_symbol()` searches ordered object scopes using GNU Hash and SysV Hash.
- Strong definitions take precedence over weak definitions; the first weak candidate is retained as fallback.
- Symbol reads are bounded by validated symbol count and readable `PT_LOAD` memory.
- `GuestProcess::exec()` resolves executable graph symbols first, interpreter graph symbols second, and the optional external resolver last.
- Tests now cover GNU hash symbol-count derivation and lookup of a defined function symbol.
- Unsupported: symbol versions, GNU unique, TLS, IFUNC execution, COPY relocations and Android linker namespace rules.
- CI for GNU hash, process graph integration and cross-object lookup is pending at last check.


### Symbol lookup hardening follow-up

- `GuestLinker::relocate()` now binds defined local, hidden, internal and protected symbols to their own object instead of passing them through global lookup.
- SysV hash lookup validates bucket and chain indices against `nchain` before reading symbol entries.
- GNU hash tests now cover a real GNU hash chain, symbol lookup and strong-over-weak precedence.
- `GuestInitialStackBuilder` NUL validation now uses the correct single-character NUL literal; earlier CI exposed a malformed multi-character literal warning.
- The first graph-integration CI attempts failed at compile time due to a const symbol-count fallback and missing `<optional>` include. Both source issues have since been corrected. The current head has new CI runs queued/in progress; no current-head pass is claimed.


### 2026-12-22 — Symbol lookup boundary and cross-object relocation tests

The following changes supersede earlier statements in this document that describe
cross-object symbol lookup as pending:

- GuestLinker::resolve_symbol() validates non-absolute symbol addresses against
  mapped PT_LOAD memory, including the complete non-zero st_size range. A
  zero-sized symbol must still point inside a mapped load segment.
- TLS and SHN_COMMON symbols are rejected explicitly; the runtime does not
  pretend to provide TLS allocation or common-symbol resolution.
- Tests cover strong-over-weak selection, weak-only fallback, out-of-range symbol
  rejection, and TLS-symbol rejection.
- A synthetic executable imports foo from libdep.so and applies an
  R_AARCH64_GLOB_DAT relocation using the dependency graph resolver. The test
  checks that the relocated value points at the dependency's mapped symbol address.

Verification boundary:

- Run 50842340384 succeeded for both Linux C++17 Debug and Release jobs,
  including configure, build and CTest. Its tested head was
  6aa361ff48bf81d76fd355ab991cb20f2b229688.
- That successful run predates the symbol-address hardening and the new tests
  recorded in this section. Those later commits require a new CI run; they are
  not yet marked COMPILED or UNIT-TESTED.
- Android NDK compilation, Android device execution and GSI boot remain unverified.


### 2026-12-22 — ELF symbol version metadata and version-aware lookup

- `GuestElfDynamicInfo` now records DT_VERSYM, DT_VERDEF/DT_VERDEFNUM and
  DT_VERNEED/DT_VERNEEDNUM metadata, including per-symbol version indices,
  provider definitions and consumer requirements.
- `GuestLinker::inspect()` validates version table addresses, symbol-table bounds,
  version indices, auxiliary chains, record counts and chain termination.
- `GuestSymbolResolver` now carries the required version name from the importing
  object's DT_VERNEED metadata to the provider lookup.
- `GuestLinker::resolve_symbol()` matches requested version names against provider
  definitions. Unversioned lookup excludes non-default hidden versions.
- Tests include versioned provider and consumer fixtures, matching and mismatching
  version lookup, malformed definition-chain rejection and a versioned cross-object
  GLOB_DAT relocation.

Verification boundary:

- The earlier cross-object test run 50873632921 failed at compile time because
  the synthetic fixture used a multi-character '\\0' literal. The fixture and
  GuestProcess path validation literals have since been corrected.
- The first version metadata parser run 50875242208 failed because two parser
  references still used a local string_address variable. The parser was corrected
  to use a validated version_string_address; later commits contain that correction.
- CI runs for the corrected parser, version-aware resolver and versioned fixtures
  are queued or in progress. No current-head CI pass is claimed.
- Android NDK, device execution and actual GSI dynamic-linker compatibility remain
  unverified. Full Bionic namespace semantics, GNU unique and IFUNC remain pending.


### 2026-12-22 — GNU RELRO protection

- `GuestElfLoader` retains PT_GNU_RELRO program-header metadata in the loaded
  image's segment list.
- `GuestLinker::inspect()` validates that the RELRO range belongs to readable
  mapped PT_LOAD memory and rejects duplicate or invalid ranges.
- `GuestLinker::relocate()` applies all staged RELA writes first, then rounds
  the RELRO range to host page boundaries and changes it to read-only with
  `GuestMemoryRegion::protect()`.
- `LoadedGuestElf::relro_applied` records successful protection. Repeated
  relocation after RELRO has been applied is rejected.
- Tests cover relocation-before-RELRO, readable relocated data after protection,
  repeated relocation rejection and an out-of-mapping RELRO range.

Current verification:

- Latest repository HEAD: `c12aad6079b065f1da68915210ac5ea6f6f0c02f`.
- The version parser's first CI run failed due two stale `string_address`
  identifiers; these were corrected in a later commit.
- Intermediate resolver CI runs failed because the resolver signature and
  GuestProcess callback had not yet both been updated to carry version names.
  The callback and test adapter have since been updated.
- CI runs for the corrected version-aware resolver, version fixtures and RELRO
  changes are queued/in progress. The latest HEAD has not yet been verified.
- Linux runtime behavior of mprotect and Android NDK compatibility still need
  CI/device verification. RELRO is applied per object after that object's
  relocation pass; the whole graph remains a candidate until GuestProcess commit.


### 2026-12-22 — Version mismatch and duplicate-index hardening

- Added an end-to-end negative relocation test: the executable requires VER_2
  while its dependency exports foo@VER_1; relocation must fail instead of
  silently binding the wrong version.
- Added malformed DT_VERNEED auxiliary-chain coverage.
- GuestLinker::inspect() now rejects duplicate DT_VERDEF indices and duplicate
  DT_VERNEED indices within the same dependency record.
- Added a fixture with two repeated version requirement entries to exercise the
  duplicate-index rejection path.

Verification:

- The previous code state through commit
  c12aad6079b065f1da68915210ac5ea6f6f0c02f passed Linux C++17 Debug and Release
  CI jobs, including CTest, in run 50876045967.
- The additional mismatch and duplicate-index tests are newer than that run.
- Runs 50877765844 and 50877791837 were in progress at the last check; the
  latest test commit a31b552a0adfbdb17c72011d7326bd2e78620677 had not yet
  received a final CI result.
- Android NDK, device runtime, actual GSI linking and boot remain unverified.


### 2026-12-22 — Graph relocation rollback and version-index uniqueness

- Version requirement indices are now globally unique within one DT_VERNEED
  metadata set; duplicate indices across separate dependency records are rejected.
- Added a GuestProcess integration test in which the executable successfully
  resolves and stages a versioned dependency relocation, but a later dependency
  contains an invalid relocation target. The exec transaction must fail while
  preserving the previously committed process entry point and stack pointer.
- This verifies candidate-graph rollback across a later-object relocation failure;
  it does not imply that individual Guest mappings are isolated from the host.

Verification:

- CI run 50876045967 passed Linux C++17 Debug and Release for the code through
  c12aad6079b065f1da68915210ac5ea6f6f0c02f.
- Runs 50877765844, 50877791837, 50877812182 and 50877884380 were still in
  progress at the last query. The newer rollback integration test commit
  52ccc88688e7dfe32f1f2c8bdc3a3ec1d28d60c1 is not yet verified by CI.
- Android NDK/device/GSI validation remains outstanding.

## Android linker namespace implementation batch

- Added `GuestLinkerNamespaceConfig` with an explicit namespace name, ordered library search paths and direct namespace links.
- `GuestObjectGraphOptions` now supports multiple namespaces and a selected default namespace. The legacy `library_search_paths` field is used only when no explicit namespace table is supplied.
- Each loaded object records its namespace. Object identity is now keyed by namespace plus resolved path, so the same path can be mapped independently in separate namespaces.
- `DT_NEEDED` lookup searches the requesting namespace first, then only its explicitly linked namespaces. A system namespace cannot implicitly resolve a vendor or product library merely because that directory exists.
- Each object graph node receives a bounded visible-object index list. GuestProcess relocation now constructs a symbol lookup scope from the requesting object's namespace visibility rather than passing the entire executable graph to every lookup.
- Added tests for denied cross-namespace lookup, explicitly linked vendor lookup, explicitly linked APEX runtime lookup, and invalid namespace links.
- This is a deliberately bounded namespace model, not yet full Bionic linkerconfig semantics. Namespace visibility is configured by the host profile; linkerconfig parsing, namespace exported-library allowlists, SONAME aliasing, permitted-path rules, isolated namespaces, and version-specific Android namespace profiles remain pending.
- The previous CI run 50877941318 passed on commit `52ccc88688e7dfe32f1f2c8bdc3a3ec1d28d60c1`. The namespace implementation commits are newer and require their own CI result; do not treat them as verified until the corresponding workflow completes.


### 2026-12-22 — ELF version hash and weak-version requirement propagation

- Extended `GuestSymbolResolver` to carry the importing object's version name, ELF version hash and `VER_FLG_WEAK` state through GuestProcess scope resolution and the external resolver fallback.
- `GuestLinker::relocate()` now extracts `vna_hash` and `vna_flags` from the matched `DT_VERNEED` entry for each versioned relocation.
- Provider lookup now requires both the requested version name and exact `vd_hash == vna_hash` match. Version hash zero is compared as a real hash value rather than treated as an omitted constraint.
- The version hash algorithm used by fixtures is the ELF SysV hash algorithm used by GNU symbol version metadata; it is distinct from the GNU hash-table DJB hash used for dynamic symbol lookup.
- `VER_FLG_WEAK` now permits an unresolved versioned relocation to continue with the relocation addend, but only when lookup reports a missing symbol (`InvalidState`). Malformed provider metadata and other resolver errors remain fail-closed.
- Tests now cover exact version hash mismatch and weak version requirement fallback. Versioned provider/consumer fixtures use calculated version hashes rather than arbitrary constants.

Verification boundary:

- Run 50911752683 passed Linux C++17 Debug and Release, including build and CTest, for commit `9c63721325039d541cb4b6bf0a21febd96b6e0ca`; this validates the preceding namespace scope type correction only.
- Version-hash and weak-version changes are newer. Run 50937410747 was in progress at the last check and targets commit `92093ce60448f910462584766c0ef0eaf7fea529`; the later test commit must also receive CI.
- Android NDK, device execution and real GSI linker compatibility remain unverified.


### 2026-12-22 — SysV ELF hash lookup build correction

- The first CI attempt for the version-hash batch exposed a compile error: the
  provider SysV hash lookup called an undeclared `elf_hash()` helper.
- Added a local, bounded SysV ELF hash implementation and changed the SysV
  `DT_HASH` bucket lookup to call it. This is the ELF version hash algorithm,
  not the GNU hash-table algorithm.
- The correction is committed as
  `fca31454cb5a3c473394f3b4680eb856d85a50b0`.
- CI runs 50937422508 (Debug and Release) failed at compilation before tests
  because of the missing helper. The correction commit requires a new CI result.
- Android NDK, device execution and real GSI linker compatibility remain
  unverified.


### 2026-12-22 — Single-pass ELF version requirement extraction

- Consolidated relocation-time `DT_VERNEED` lookup into one search per
  versioned relocation. The same matched record now supplies version name,
  SysV ELF version hash and `VER_FLG_WEAK`.
- Missing version metadata remains a hard `InvalidArgument` failure. The
  change does not weaken malformed-metadata handling or resolver error policy.
- Committed as `954d10f744d3cfeca8fb82dc73a65d8d6cb9f936`.
- CI for the preceding SysV hash correction was still queued/in progress at
  the time of this update; this optimization also requires its own CI result.


### 2026-12-22 — ELF SONAME, RPATH and RUNPATH metadata parsing

- `GuestElfDynamicInfo` now retains the optional `DT_SONAME`, `DT_RPATH`
  and `DT_RUNPATH` strings in addition to the existing `DT_NEEDED` list.
- `GuestLinker::inspect()` resolves all four dynamic string-reference kinds
  through the bounded `DT_STRTAB` reader. The string table must be mapped and
  readable; every referenced string must terminate inside `DT_STRSZ`.
- Duplicate SONAME/RPATH/RUNPATH tags are rejected. SONAME must be non-empty
  and must not contain a slash. RPATH/RUNPATH are retained as raw colon-list
  strings; expansion, precedence, origin resolution and permitted-path policy
  are not implemented by this parser batch.
- Added parser tests for SONAME, RPATH, RUNPATH, DT_NEEDED coexistence and an
  out-of-range SONAME string offset.

Verification boundary:

- Run 50939263943 passed Linux Debug/Release and CTest for commit
  `fca31454cb5a3c473394f3b4680eb856d85a50b0`.
- Commits `954d10f744d3cfeca8fb82dc73a65d8d6cb9f936` and the metadata parser
  commits are newer than that successful run. Their current-head CI must finish
  before these changes are marked COMPILED or UNIT-TESTED.
- Android NDK, device execution, SONAME alias resolution, RPATH/RUNPATH path
  expansion and real GSI linker compatibility remain unverified.

### 2026-12-22 — Current-head CI verification and dynamic-path parser gate

- Run `50943872305` completed successfully for commit
  `39f504a24e9db9e328f2e2d3af42fb13921becdc`.
- Both `Native CMake / C++17 (Debug)` and
  `Native CMake / C++17 (Release)` completed Configure, Build and Test
  successfully. This includes the SONAME/RPATH/RUNPATH metadata parser fixture
  and its out-of-range SONAME string-offset rejection case.
- The diagnostic added for the previously failing dynamic-path fixture did
  not need to report a failure: the current-head Debug and Release CTest
  executions both passed.
- This is Linux CI evidence only. It does not validate Android NDK compilation,
  Android runtime behavior, Bionic compatibility, GSI import, Guest ARM64
  instruction execution or Guest boot.

Next linker implementation slice:

1. Add namespace-scoped SONAME aliases to the dependency graph. A SONAME alias
   must never be visible outside the requesting namespace and its explicitly
   linked namespaces.
2. Reject ambiguous duplicate SONAME registrations within one namespace
   rather than selecting an arbitrary object.
3. Add tests for alias reuse, namespace visibility denial, linked-namespace
   alias visibility and duplicate SONAME handling.
4. Implement RPATH/RUNPATH search only after SONAME identity is stable. Preserve
   ELF precedence: RUNPATH supersedes the same object's RPATH, RUNPATH applies
   to direct dependencies, and inherited RPATH is propagated down dependency
   traversal. Resolve $ORIGIN against the requesting object's directory and
   constrain every expanded path to the configured namespace permitted roots.

### 2026-12-22 — SONAME alias behavior tests

- Added synthetic graph fixtures with independently configurable SONAME and
  DT_NEEDED entries.
- Added a graph test proving that after `libdep.so` is loaded, a later
  `DT_NEEDED: libalias.so` reuses that object's `DT_SONAME: libalias.so`
  without opening or mapping a second file.
- Added a duplicate-SONAME test proving that two distinct objects registering
  the same SONAME in one namespace cause graph construction to fail.
- The previous SONAME implementation commit
  `94886a368dd4a933b2d1e2f201e06048d14ff8fc` passed Linux C++17 Debug and
  Release CI, including CTest, in run `50946553439`.
- The new tests are committed separately and require a new CI run. They are
  SOURCE-WRITTEN only until that run completes.
- Linked-namespace alias lookup follows the existing direct namespace-link
  visibility rule. Dedicated cross-namespace alias fixtures and full
  linkerconfig/exported-library allowlists remain pending.

### 2026-12-22 — Namespace-bounded RPATH/RUNPATH dependency search

- `GuestObjectGraphLoader` expands `$ORIGIN` and `${ORIGIN}` against the requesting ELF object's directory and feeds the resulting directories into actual `DT_NEEDED` file lookup.
- Dynamic path entries must be absolute after token expansion. Empty colon-list components and unsupported `$` tokens are rejected.
- Expanded paths are normalized component-by-component; attempts to escape the Guest root are rejected. A normalized dynamic directory must be equal to or below one of the requesting namespace's configured `search_paths`, which are currently the permitted roots.
- `DT_RUNPATH` takes precedence over the same object's `DT_RPATH` and is used only for that object's direct dependencies. When RUNPATH is absent, the object's RPATH is searched before inherited ancestor RPATH entries and is propagated to descendants.
- Dynamic directories are searched before the namespace's configured default search paths. Linked namespaces continue to use their own configured search paths; requester dynamic paths are not forwarded into linked namespaces.
- Added synthetic graph tests for `$ORIGIN/../lib`, RUNPATH-over-RPATH precedence, unknown-token rejection and path escape rejection.
- Code commit: `e718ddfa31844d59ecf59c796bb6d27c1e3b8eb8`.
- Test commit: `65e1fed6607b24ce759418e028d96720b43e4463`.
- CI run `50950534393` was observed running for the code commit before the test commit. The test commit requires its own CI result; do not mark this slice verified until the latest-head Debug and Release jobs complete.
- Android NDK/device execution, Bionic linkerconfig semantics, exported-library allowlists, and real GSI compatibility remain unverified.


### 2026-12-22 — RPATH inheritance and namespace-boundary hardening

- Corrected dynamic-path token parsing so `$ORIGIN` and `${ORIGIN}` are accepted only as complete tokens followed by a path separator or the end of the component. Prefix lookalikes such as `$ORIGINsuffix` are rejected.
- Preserved transitive RPATH inheritance within the same linker namespace. A child object's own RPATH remains ahead of inherited ancestor entries; RUNPATH remains direct-dependency-only.
- Stopped inherited RPATH directories from crossing a namespace boundary when a dependency resolves in an explicitly linked namespace. This prevents a system namespace's RPATH from becoming an implicit search path inside vendor/APEX namespaces.
- Added graph tests for transitive inherited RPATH, non-inherited RUNPATH, cross-namespace RPATH isolation, and malformed ORIGIN token rejection.
- Code commit: `68052cae90d379d52e01c0b4a8993542bfcee5c8`.
- Test commit: `36cfea28b6843efda57ce63979ec9eda04ca1424`.
- CI runs `50953067614` and `50953076004` were observed in progress with Debug and Release jobs. Do not mark this slice passed until both latest-head runs complete successfully.
- Prior RPATH/RUNPATH implementation and tests passed Linux C++17 Debug/Release in runs `50950534393` and `50950575017`.
- Android NDK, device execution, full Bionic linkerconfig/exported-library allowlists, and real GSI compatibility remain unverified.


### 2026-12-22 — Explicit linker namespace library export allowlists

- Extended `GuestLinkerNamespaceConfig` with
  `linked_namespace_libraries`: a per-requester, per-target namespace map of
  permitted library names. A namespace link without a matching non-empty
  allowlist entry does not authorize loading libraries from that namespace.
- Cross-namespace `DT_NEEDED` lookup now checks the requesting namespace's
  explicit export list before searching the target namespace. Namespace-local
  lookup remains unchanged.
- SONAME reuse across a namespace boundary is also allowlist-gated.
- Each loaded object records the filename, SONAME and dependency aliases by
  which it is visible. Relocation symbol scopes include linked-namespace
  objects only when at least one recorded name is explicitly exported to the
  requester; this prevents namespace links from implicitly exposing every
  loaded object in the target namespace.
- Invalid policy targets, malformed library names and duplicate allowlist
  entries are rejected during namespace initialization.
- Added positive and negative graph tests: an explicitly exported vendor
  library resolves and enters the requester-visible symbol scope; the same
  dependency fails closed when the link has no export entry.
- This is a bounded namespace export policy layer, not a complete Android
  linkerconfig parser or full Bionic namespace implementation. Permitted paths,
  isolated namespace semantics, APEX profiles and Android-version defaults
  remain separate work.
- Code commits: `3dc8da4559264351b1c7257a251abe0dfbf0ed00`,
  `3717955b617df89bc000a459cea621e5662abad6`,
  `190190ea1b9424c8824c2fb317c8911d9a6ed4ba`.
- Test commit: `280aa3288d300d68571174ca12f8922f43b3dff7`.
- Latest-head Linux C++17 Debug/Release CI is required before marking this
  slice verified. Android NDK/device execution and real GSI compatibility are
  not established by these native tests.


### 2026-12-22 — Namespace export policy correction and permitted paths

- CI exposed two legacy namespace-link fixtures that did not declare exported
  libraries. Updated the vendor and APEX fixtures to explicitly export
  `libdep.so`; missing export declarations remain intentionally fail-closed.
- Added `GuestLinkerNamespaceConfig::permitted_paths`, separate from
  `search_paths`. Expanded RPATH/RUNPATH directories are now checked against
  permitted roots. When the field is empty, `search_paths` remains the
  compatibility fallback for existing single-namespace configurations.
- Added positive coverage for a dynamic directory under an explicitly
  permitted root but outside the namespace's default search paths, and negative
  coverage for a directory outside all permitted roots.
- Commits: `f3bb69c2b3dc27cf741c5cb9b262d1c36b66570a`,
  `09d6abf3b84c2b12e79b82a176092870f920b62f`,
  `21c5749bfc2018456250d56ebbce727192178da9`,
  `830cb600df4f72fd0034980933962b60add1087d`.
- Earlier namespace export CI runs failed at the legacy vendor fixture
  (`linked_vendor_graph.ok()`) because it lacked an explicit allowlist.
  The fixture has been corrected; the current permitted-path and updated
  namespace test commits require fresh Debug and Release CI results.
- This remains a configuration model and bounded path-policy implementation,
  not a parser for Android linkerconfig files or a complete implementation of
  Bionic namespace flags, APEX namespace profiles, or isolated namespace rules.


### 2026-12-22 — Cross-namespace SONAME alias authorization tests

- Added a vendor fixture where the file is opened by the dependency filename
  `libdep.so` but advertises `DT_SONAME: libvendor-api.so`.
- The requester can reuse the loaded object for a second dependency only when
  both the physical dependency name and SONAME alias are present in its
  linked-namespace export allowlist.
- Added a negative case where the physical name is exported but the SONAME
  alias is not; graph construction must fail closed instead of reusing the
  object through an unauthorized alias.
- Test commit: `99938547e29d13a5b82d2223e102595a3d1620ff`.
- Latest CI status must be refreshed against this commit before the namespace
  export and permitted-path slices are marked verified.


## Bionic-style isolated namespace path policy

`GuestLinkerNamespaceConfig::isolated` models the Bionic namespace isolation switch. It defaults to `false` for compatibility with existing configurations. When enabled, a dependency candidate is accessible only when its containing directory exactly matches one of `search_paths`, or is equal to/descended from one of `permitted_paths`. `search_paths` do not implicitly grant access to their subdirectories. An empty `permitted_paths` therefore grants no additional subdirectory access.

RPATH/RUNPATH entries are normalized and used as candidate search directories; they are not rejected merely because the directory itself is outside an isolated namespace. The resulting candidate path is checked before file access. This mirrors the distinction in Bionic between search directories and the isolated namespace's library-path accessibility check. This implementation does not yet implement every Bionic linker namespace feature (for example anonymous namespace behavior, ASan path overrides, and full `dlopen` pathname semantics).

Tests cover exact search-path access, permitted subdirectory access, rejection of an unpermitted subdirectory, and unrestricted path checking for a non-isolated namespace.


### 2026-12-22 — Non-isolated namespace nested RPATH test correction

- The Debug CTest failure in run `51012415614` was an incorrect test expectation, not a linker implementation failure. The fixture configured `/system/lib` as the fallback permitted root and then expected `/system/lib/nested` to be rejected, even though the path is a descendant of that permitted root.
- Updated the non-isolated namespace case to assert successful resolution of `/system/lib/nested/libnested.so`. The isolated namespace case continues to reject that same nested directory unless it is explicitly listed under `permitted_paths`.
- The correction is committed as `b0bca30bbe6b1fbc77c716ae1c212527063d68a0`. A fresh Debug/Release CI run is required; the commit is not yet verified.


### 2026-12-23 — Canonical Guest linker namespace path validation

- Tightened absolute path validation used by Guest executable paths, namespace search paths and permitted roots. The validator now rejects repeated separators, trailing separators, dot components and parent traversal; the root path `/` remains valid.
- This prevents semantically equivalent but textually different roots from bypassing or confusing namespace permitted-root comparisons, especially when expanded RPATH/RUNPATH directories are normalized before policy checks.
- Added negative tests for namespace search paths `/system//lib64` and `/system/lib64/`.
- Source commit: `fb5253fd1df91fe6c8f73f2961fd3473f77bea56`.
- Test commit: `dab77249fb36330ac00c1933db05f1fabd18ad75`.
- Fresh Linux C++17 Debug/Release CI is required before this validation change is considered verified. Android NDK/device and real GSI validation remain outstanding.


### 2026-12-23 — Bionic generated linkerconfig parser

- Added `GuestLinkerConfigParser` for the generated Bionic `ld.config.txt`
  format. This is intentionally distinct from Soong `linker.config.json` and
  compiled `linker.config.pb`, which are inputs consumed by linkerconfig
  while generating runtime configuration.
- The parser selects the section mapped to a Guest executable through
  `dir.<section>=<directory>`, parses section properties, and materializes
  the `default` namespace plus `additional.namespaces`.
- Parsed namespace properties include `isolated`, `search.paths`,
  `permitted.paths`, `links`, and per-target `link.<target>.shared_libs`.
  The Bionic `+=` operator is supported for namespace lists and the
  colon-separated path/shared-library lists with their corresponding
  separators.
- `${LIB}` is expanded using the explicit Guest parser option (default
  `lib64` for the ARM64 Guest target); the parser does not infer the Host
  process ABI. Executable-directory mappings have trailing separators
  normalized consistently with Bionic.
- Input size, line count, property count, namespace count, names, library
  names and absolute paths are bounded and validated. Unsupported `+=`
  properties and malformed lines fail closed.
- Added CTest coverage for section mapping, namespace expansion, path
  substitution, isolated state, namespace links, shared-library append,
  missing sections, invalid booleans and unmatched executable paths.
- The parsed model can be supplied to `GuestObjectGraphOptions::namespaces`.
  This first slice does not yet implement Bionic ASan/HWASan path overrides,
  target SDK version files, namespace visibility/export semantics,
  `allowed_libs`/deprecated `whitelisted`, or complete VNDK/APEX profile synthesis,
  or complete Bionic path-resolution behavior.
- Source commits: `f13c1021f2a801a30459635a4e81ffdd8b9e9737`,
  `b6d158f6b979d84bc8209afbd6a8b1ce6395afa9`,
  `f9035b944cf86ffa5500694372f0eff16f7e2b60`.
- Integration commits: `66aae6277c2380f448966a2388e514b4ea9fdcb0`,
  `45fb5f99fe71e1532f9671b0ced3c5ba45c38158`,
  `ec78b71fd58ef6214ff1065bd86692fb4726b7dd`.
- Fresh Linux C++17 Debug/Release CI is required before this parser is marked
  compiled or unit-tested. Android NDK, device and real GSI validation remain
  outstanding.


### 2026-12-23 — Linkerconfig to object-graph adapter

- Added `make_guest_object_graph_options()` to transfer the parsed Bionic
  namespace model into `GuestObjectGraphOptions`, while preserving caller
  resource limits and other graph-loader options.
- The adapter verifies a present default namespace, unique namespace names,
  valid link targets and explicit non-empty cross-namespace shared-library
  allowlists. Missing export policy fails closed rather than silently widening
  visibility.
- Added test assertions for successful options conversion and preservation of
  the default graph object limit.
- CI run `51277951328` validates the line-ending fixture correction; later
  adapter commits have separate queued/running CI runs. Do not treat this
  feature slice as fully verified until the latest Debug and Release jobs pass.
- Commits: `0e139af7d89f437e2eab01c5122cb1bf8304f620`,
  `96648cfc78a79aebddbb58597fa50cf9e984bd3b`,
  `ed20bf46a645e1cfff585035900c28720e07791a`,
  `f8b2ca0dfeb4a1603974597df1386496fb7a8a4b`.


### 2026-12-23 — Guest VFS linkerconfig loading

- Added load_guest_linker_config() to read /linkerconfig/ld.config.txt
  through the GuestFileReader abstraction only; no Host filesystem fallback
  or Host path interpretation is introduced.
- The loader validates the configured Guest absolute path, passes an explicit
  maximum byte count to the reader, independently rejects an oversized
  returned buffer, and propagates Guest VFS read errors without rewriting
  their error codes.
- Added load_guest_object_graph_options() to connect Guest VFS loading,
  executable-section selection, parsing and the existing fail-closed graph
  namespace adapter.
- Tests cover successful Guest VFS loading, end-to-end graph option creation,
  missing config, byte-limit enforcement and path traversal rejection.
- This is parser/loader unit coverage only. It does not yet prove compatibility
  with real generated linkerconfig files from every Android release, nor does
  it implement Bionic's complete linker namespace semantics.


### 2026-12-23 — Bionic namespace allowed-library policy

- Added parsing for `namespace.<name>.allowed_libs`, the current Bionic property that restricts libraries loadable from a namespace, and deprecated `whitelisted` compatibility.
- A namespace may declare only one of the two properties. The parser rejects conflicting declarations; an explicitly present empty list remains distinguishable from an absent property.
- Extended `GuestLinkerNamespaceConfig` with an explicit-presence bit and bounded allowlist. `GuestObjectGraphLoader` validates names and rejects dependency reads not present in the target namespace allowlist before accessing Guest VFS.
- Tests cover current and deprecated property parsing, conflicting declarations, linked-namespace allow/deny behavior, and empty allowlist denial. SONAME reuse also checks the target namespace allowlist.
- Code commits: `aa99fd9476b744c4d70dc4f7bdbe85added9325f`, `176c89dc1ee152eb549a1e9844270dafdd0eb568`, `dca6ff9a8b0c8395c1e41bbd99087b2a4e2e7bbc`, `ee68591ae6b43f020778eae7b4d797535155347e`.
- Test commits: `d8cc01d2e5ada81d93644749945b2b42777baf30`, `dc4d835c1eef8fc593acbcb00b6cbf469b571e86`.
- Android NDK/device validation remains pending.
- AOSP format reference: `ld.config.format.md` documents `allowed_libs` as current and `whitelisted` as deprecated. Full Bionic `dlopen` pathname parity is not claimed.
- CI runs for the source/test commits are queued or running; Debug/Release completion is not yet confirmed.


### 2026-12-23 — Bionic namespace visibility and allow-all link semantics

- Parsed `namespace.<name>.visible` as a strict boolean and retained it in `GuestLinkerNamespaceConfig`. This models Bionic exported-namespace discoverability metadata; it does not yet implement the public `android_get_exported_namespace()` API surface.
- Parsed `namespace.<name>.link.<target>.allow_all_shared_libs`. A link must declare either a non-empty `shared_libs` list or `allow_all_shared_libs=true`; the two forms cannot be combined.
- Graph lookup and relocation visibility now honor an explicit allow-all link. The target namespace's own `allowed_libs` policy remains independently enforced, so a source namespace cannot bypass the target namespace policy.
- Added tests for visible metadata, malformed booleans, missing link policy, conflicting link policy, and an allow-all cross-namespace dependency.
- AOSP format references: Bionic `ld.config.format.md` documents `visible`, `allowed_libs`, and `allow_all_shared_libs`; linkerconfig implementation confirms `shared_libs` and allow-all are mutually exclusive.
- Linux Debug/Release CI must pass before this slice is considered verified. Android NDK/device execution and real GSI linker compatibility remain outstanding.

### 2026-12-23 — Explicit Bionic ASan linker namespace profile

- Added `GuestLinkerSanitizerMode::{None, Address}` to the Guest linker
  parser options. The default remains `None`; enabling ASan is an explicit
  Guest runtime-profile decision and is never inferred from the Host process.
- In `Address` mode, each namespace reads only
  `asan.search.paths` and `asan.permitted.paths`. In `None` mode it reads
  only the standard `search.paths` and `permitted.paths`. Missing ASan
  properties produce empty effective lists; the parser does not silently
  fall back to non-ASan paths.
- The selected paths still pass through the same bounded `${LIB}`
  expansion and canonical absolute-path validation. Namespace visibility,
  library allowlists and links are unchanged by the sanitizer selection.
- Added test coverage for ASan path selection, `${LIB}` expansion, and the
  fail-closed behavior when a namespace has no ASan-specific path properties.
  Corrected the linkerconfig fixture to declare the framework namespace link
  that its `allow_all_shared_libs` property configures.
- AOSP format references:
  `platform/bionic/linker/ld.config.format.md` documents the standard and
  ASan search/permitted path pairs. Linkerconfig's namespace implementation
  emits ASan path lists independently from standard paths.
- Commits: `09312eb0235f2539b9545bc7484d71cb07cf46c6`,
  `4cf631abb0b0176c60e6548e70d432a61ce6f2e4`,
  `bc529e648989164a22faa0715ce44f8a116f20af`.
- Latest Debug/Release CI must complete successfully before this slice is
  considered verified. This remains parser/profile selection only; it does
  not implement ASan shadow memory, runtime interceptors, sanitizer runtime
  loading or Guest process instrumentation.

### 2026-12-23 — Explicit Bionic HWASan linker namespace profile

- Extended `GuestLinkerSanitizerMode` with `HardwareAddress`.
- The parser selects `namespace.<name>.hwasan.search.paths` and
  `namespace.<name>.hwasan.permitted.paths` only when the Guest runtime
  explicitly selects HWASan. The normal and ASan modes continue to select
  their own property pairs without merging path lists.
- HWASan selection is a path-configuration feature only. It does not imply
  that the Host CPU, Guest runtime, compiler instrumentation, HWASan runtime,
  tagged-address ABI, or memory-tagging support is available.
- Tests cover HWASan path precedence and `${LIB}` expansion for the ARM64
  `lib64` profile.
- AOSP references:
  - `linker/linker_config.cpp` selects the `.asan` or `.hwasan` property
    prefix based on the active linker sanitizer mode.
  - `linker/linker.cpp` defines HWASan default paths only for AArch64.
  - `linker_config_test.cpp` includes generated HWASan namespace path
    properties.
- Sources:
  https://android.googlesource.com/platform/bionic/+/master/linker/linker_config.cpp
  https://android.googlesource.com/platform/bionic/+/master/linker/linker.cpp
  https://android.googlesource.com/platform/bionic/+/refs/heads/android14-security-release/linker/linker_config_test.cpp
- Commits: `d418dbc43be14c39e826a50e45c492d1cb89461e`,
  `f6076148f8ce5f2b44a2cbff451f0b54e4941a49`,
  `ae00644dcdb602d7cc7f259eab39b3862773aa12`,
  `2f7723fbaef53bb86287dd927320aa5a8e94ca1d`.


### 2026-12-23 — Bionic target SDK version opt-in metadata

- The `ld.config.txt` section parser now recognizes `enable.target.sdk.version`.
- The value is strict boolean syntax (`true` or `false`); malformed values fail closed.
- `GuestLinkerConfig::enable_target_sdk_version` preserves the section's opt-in decision, defaulting to false when the property is absent.
- This is configuration metadata only. Reading the executable-directory `.version` file, falling back to the Guest platform API level, expanding `${SDK_VER}` in linker paths, and applying the resulting target SDK version to Guest runtime compatibility state are not implemented by this change.
- AOSP documents that the flag enables reading `dirname(executable_path)/.version`, and that the parsed value feeds linker path substitutions and linker configuration state. See the Bionic implementation and format documentation.


### 2026-12-23 — Bionic executable target SDK version loading

- `GuestFileReader` now has an explicit missing-file result contract: missing paths return `EngineErrorCode::FileNotFound`; permission and I/O failures must not be translated into absence.
- When the selected linkerconfig section enables `enable.target.sdk.version`, `load_guest_linker_config()` reads `dirname(executable_path)/.version` through the Guest VFS with a 64-byte default bound.
- A present `.version` file must contain one positive decimal integer in the signed-int range after surrounding whitespace is trimmed. Empty, malformed, zero, overflowed and oversized values fail closed.
- A missing `.version` file falls back only to an explicitly supplied Guest platform API level. If no valid Guest API level was supplied, loading fails instead of guessing from the Host build SDK.
- The resolved target SDK version is retained in `GuestLinkerConfig::target_sdk_version` and expands `${SDK_VER}` in namespace search/permitted paths. Config sections without the opt-in do not read `.version`.
- Tests cover explicit version 33, fallback API 35, absent fallback, malformed and empty files, oversized input, and path expansion.
- This remains linkerconfig metadata/path selection; it does not yet set Android framework compatibility state or implement target-SDK-dependent syscall/property behavior.
### 2026-12-23 — Bounded Guest property area model

- Added `GuestPropertyArea`, an in-process, per-instance property store implementing `GuestPropertyReader`. Each Guest VM owns its own instance; no global current-VM pointer or Host property lookup is used.
- Reads use shared locking. Writes use exclusive locking and copy-on-write candidate maps, so a multi-property update is committed atomically or rejected without partial mutation.
- Property updates are bounded by configurable property count, aggregate storage bytes, batch size, name length and value length. Names reject invalid characters, empty segments and embedded separators; values reject embedded NUL. Default value storage permits at most 91 bytes plus the terminating NUL, consistent with Bionic's `PROP_VALUE_MAX` of 92.
- `EngineErrorCode` now distinguishes `PermissionDenied`, `ServiceUnavailable`, `TransportFailed` and `IoError`; linkerconfig loading propagates Guest property-service errors without collapsing them into missing-property results.
- `ro.*` properties are one-time initialization values and cannot be set again. Each successful non-empty batch increments one monotonic serial. Snapshots capture serial and sorted key/value pairs under one shared lock.
- Tests cover read limits, missing/invalid properties, atomic batch rollback, read-only property enforcement, byte/count limits, independent Guest instances, concurrent writers and consistent snapshots.
- Important compatibility boundary: this is the engine's storage model, not the Android Bionic `prop_area` shared-memory wire format. Android's property trie/record layout, mapped read-only area, property-info area, property-service Unix-domain socket protocol, authorization and SELinux policy are not implemented by this slice.
- Source commits: `bc37bb1b82b476eaf0c9f468d4b83955e6689c51`, `20c22aefe7ecbe371899e759afab6934ec94d575`, `70cae0cb455fcb09885bbd793f8071a332961df9`, `c0b25e689f962ed563f4abca55ef0c4a51854b12`, `11934c63a052e19a187df53a5cac972f7a644df1`, `e43745ad3115d34154ad2b4ee2f47e0df5c45f14`, `780591198bf2c07fe46d9541c513f1ca72977129`, `2521992a5e67f1e620d0cd9a169c127ef45dca2d`.
- Test/build commits: `ba7a300b05b485eadaca510fa13c529f777a9a0b`, `91d8148d80bdeec5e325f2d419952dcec63285db`, `f35be17674f1b7d79e053319b5d2ee3a1c0e0df1`, `f2f64ba9bcb8c2fc5fe861ddac402c300eceb31b`, `d28e3c047f7267ce036977cb4456d4c16186b3f3`.
- Linux C++17 Debug/Release CI is pending. Android NDK/device and real Guest property-service integration remain unverified.

### 2026-12-23 — Guest property service input for Bionic VNDK linker paths

- Added `GuestPropertyReader` as an instance-scoped abstraction for reading Guest Android properties. Its contract explicitly forbids consulting Host Android properties; missing values use `FileNotFound`, while transport, permission and initialization failures preserve their error codes.
- Added Guest-property-backed overloads of `load_guest_linker_config()` and `load_guest_object_graph_options()`. They read only `ro.vndk.version`, cap the value at 16 bytes, and feed the value into a parser copy without mutating the caller's parser.
- A missing property is treated as an absent Guest VNDK version, matching Bionic's empty-value behavior. Invalid versions fail through the existing strict parser validation; non-missing property-service errors propagate.
- Tests cover numeric version expansion through the full Guest VFS loader, graph-options integration, missing property behavior, invalid values, oversized values and property-service failure propagation.
- This adds the interface and linker integration only. A concrete Android Guest property-area implementation and its Binder/property-service lifecycle are still pending; no Host property fallback exists.
- Source commits: `d8e4d896552daf0150b02af3d470554ccbdc6ebd`, `769be5f0470fcffbc52d13c23496d412afb7ef74`, `ea388862ad9eb929a45b842e3ca1a3c281decd15`.
- Test commits: `13075defd6ca0e4dbf85430e86a264ed03330c38`, `ce47ae9bd88aa3fcdfd0ca4bdfb20383a5266248`.
- Linux C++17 Debug/Release CI must pass before this slice is marked verified. Android NDK/device and real GSI property-service validation remain outstanding.

### 2026-12-23 — Bionic VNDK linker path variables

- `GuestLinkerConfigOptions::vndk_version` accepts the raw Guest `ro.vndk.version` value. It is explicit Guest metadata; the parser never reads Host system properties or guesses a version from the Host.
- `${VNDK_VER}` expands to `-<version>` and `${VNDK_APEX_VER}` expands to `v<version>`. An absent value or `current` expands to an empty string, matching Bionic's `Config::get_vndk_version_string()` behavior.
- The supplied value is restricted to a bounded decimal version (or `current`) before it can participate in a Guest path. Both search and permitted paths use the same substitutions before canonical-path validation.
- Tests cover numeric expansion, the empty/current behavior, and rejection of path-injection values.
- AOSP references: Bionic obtains `ro.vndk.version` from the Guest property service, skips empty/`current` values, and prefixes the other values with the requested delimiter: `-` for VNDK and `v` for VNDK APEX.
- This parser option is not yet wired to a Guest Android property service. The image/property metadata ingestion layer must supply the value before parsing. It does not synthesize VNDK metadata from partition names.
- Source: https://android.googlesource.com/platform/bionic/+/7123abff5170eea24a895e673562815a11fa53ca/linker/linker_config.cpp


### 2026-12-23 — Read-only Bionic property area image parser

- Added `GuestPropertyAreaImage`, an owned immutable snapshot parser implementing `GuestPropertyReader`. It accepts bytes supplied by the Guest image/VFS layer and does not open Host property files or map arbitrary Host paths.
- The supported wire profile is the current Bionic `PROP_AREA_MAGIC=0x504f5250`, `PROP_AREA_VERSION=0xfc6ed0ab` layout: 128-byte area header, 32-bit data-relative offsets, 32-bit trie segment lengths, a hybrid trie/BST and the fixed `prop_info` serial/value/name record.
- Parsing validates image and `bytes_used` bounds, alignment, root-node shape, node/name/value terminators, property serial dirty state, trie BST ordering, full property-name agreement, duplicate references, cycles/shared nodes and configurable resource limits. It reads scalar fields with `memcpy` and never reinterprets untrusted bytes as native C++ structs.
- The parsed property set is copied into owned strings and sorted for bounded binary-search reads. A caller can safely keep the resulting reader after the source image buffer has been released.
- The parser intentionally rejects the legacy `0x45434f76` compatibility area version and any other unknown layout. Legacy TOC-based property areas and later long-value/flagged `prop_info` variants need separate versioned decoders; they are not silently interpreted as this layout.
- Added synthetic binary fixtures covering successful reads, missing/short reads, header/version rejection, invalid `bytes_used`, out-of-range offsets, cycles, malformed names/values, dirty serials and configured limits.
- Source commit: `178d2737c487144b9cb42f41ef6daad7d4694857`, `5e86079dff25417b1a8feb407991a056a6fe6023`, `c551f2b3ed262a932e91dbd78ecd62231f7395bd`, `3f64e8d829795e010dcb5e8d55e4d862c32da849`, `64f1ba175c9c76cf27df45c0e8c9df26ba643a28`, `33347aa5d21b229034dcb919f934c1b6a2e8a1b7`.
- Test/CMake commits: `5ed81741ad7f93d27aba425be1d86b7a5e30db65`, `dd2391c73d23a81174a615b7faebb0d61099acc9`, `0a309968912f4dd319aa5f0fedc07be626e70a80`, `f1a86f7f467598d6d644b60d2e62b39b4a71bfd6`.
- AOSP references: `libc/bionic/system_properties.cpp` at commit `c2c36b661cf80f88305fc15907a6df16a0342862`, including the area header, trie node, property info, magic/version and property service socket implementation.
- This parser is source-written, not yet CI-verified. It does not implement the Guest property-service Unix-domain socket, SELinux authorization, shared-memory publication or live mutation notifications.

- Follow-up regression correction: `engine_tests.cpp` now expects Bionic's empty `${VNDK_APEX_VER}` substitution to preserve the literal preceding dot; commit: `0dfeee97d4228a79aeb815d58e8e9692104ed202.

## Guest Property Service Protocol

The property service write path is modeled as the AOSP Unix-domain socket protocol, not Binder. Legacy v1 uses command 1 followed by fixed 32-byte property-name and 92-byte property-value fields; v2 uses command 0x00020001 and uint32 length-prefixed name/value byte strings, then reads a uint32 service result. The protocol version is selected from the Guest `ro.property_service.version` value by the caller; no Host property socket or Host property lookup is used.

Reads remain sourced from the Guest's read-only `prop_area` snapshot because Bionic reads properties from the mapped property area while property writes are sent to init over the property service socket. `GuestPropertyServiceClient` therefore composes an injected Guest property snapshot reader with an instance-scoped `GuestPropertySocketTransport`. The transport is responsible for Guest namespace/socket routing and, for legacy v1, treating peer connection close as the acknowledgement. This implementation defines the transport contract; it does not yet provide a concrete Host POSIX socket connector or a complete init property-service daemon.



### 2026-12-23 — POSIX Guest property-service socket transport

- Added `PosixGuestPropertySocketTransport` using AF_UNIX/SOCK_STREAM and an injected per-VM endpoint provider. The endpoint is resolved for the requested `VmInstanceId`; no Host property-service path is hard-coded or used as a fallback.
- Each update owns one RAII file descriptor and one connection. Connect is non-blocking with a bounded poll timeout; request writes handle short writes and EINTR; response reads are bounded and distinguish timeout, early EOF, malformed trailing data and socket errors.
- V2 reads exactly the four-byte little-endian service result. Legacy v1 treats peer close as the success acknowledgement and rejects unexpected response bytes.
- Added local Unix-domain socket integration tests for v1 close acknowledgement, v2 response handling, request delivery and invalid endpoint rejection.
- This transport is a POSIX implementation for a Host-visible socket endpoint belonging to a Guest namespace. It does not create or expose a Host Android property socket, and it does not implement the init daemon, peer-credential authorization, property_contexts or SELinux checks.
- CI run for the preceding protocol/client commit `e912f73ae9c30264744dcd689badc857391efc44`: run `51327985232` completed successfully. The transport commits trigger their own Debug/Release validation; do not treat this slice as verified until those jobs pass.
- Commits: `f1d61ffac6bd9abbde8a130d0c5044dfe1e78ac3`, `f340622e2673521306cc58c77f69f6969f37ad43`, `aa804487d280c28f73c63d73e62d2896a8ca469a`, `c7d71f7d5183d4dde86e7bc4490e715d75736779`.


### 2026-12-23 — Guest property service dispatcher and fail-closed authorization

- Added `GuestPropertyServiceDaemon` as a bounded protocol dispatcher. It validates the supplied VM identity, decodes v1/v2 frames, invokes an injected authorization policy, and writes only through an injected Guest property writer.
- Added `GuestPropertyPeerIdentity` carrying VM instance, UID, GID, PID and an optional security-context string. The accepted-socket owner must obtain these values from the actual Guest endpoint; the dispatcher does not trust data embedded in the request.
- Added `DenyAllGuestPropertyAuthorizationPolicy` as the safe default. No property writes are allowed until an explicit policy adapter is provided. Policy errors are treated as denial.
- Added `GuestPropertyAreaWriter` adapter. Existing GuestPropertyArea validation and immutable `ro.*` semantics remain in force.
- V2 returns the four-byte service error. V1 emits no response payload and requires the caller to close the connection; the dispatch result retains the internal error because legacy framing cannot report it.
- Added daemon tests for default denial, successful policy-gated write, VM isolation, authorization failure and v1 close semantics.
- Fixed Release-only test defect: side-effecting socket setup/send calls are no longer placed inside `assert()`, which is compiled out under `NDEBUG`.
- Scope: this is not yet a listening daemon or a full Android init property service. A real socket accept loop, trusted peer-credential acquisition, property_contexts policy, SELinux checks and Guest init integration remain separate work.


### 2026-12-23 — Authenticated Guest property peer credentials

- Added `GuestPropertyPeerCredentialProvider` so the socket acceptor obtains identity from the accepted file descriptor rather than from protocol payload fields.
- Added `PosixGuestPropertyPeerCredentialProvider` using kernel `SO_PEERCRED` to obtain PID, UID and GID. VM instance identity is supplied by the trusted listener/acceptor that owns the Guest endpoint.
- Invalid descriptors, invalid VM IDs, unavailable `SO_PEERCRED`, and incomplete kernel credential responses fail closed.
- The provider deliberately leaves `security_context` empty. `SO_PEERCRED` does not establish SELinux identity; a separate platform-specific `SO_PEERSEC` adapter and Guest `property_contexts` policy are still required before allowing property writes.
- Added socketpair tests comparing returned credentials with kernel process credentials and validating invalid input.
- This is credential acquisition only, not a complete connection handler or listening daemon. The caller remains responsible for accepting only sockets belonging to the intended Guest namespace and for supplying the corresponding VM instance ID.
- Source commits: `992ae5c751ac9a575c0c98d1e12bc7b43176fc5b`, `d4867bb63664a1e34a61e4c2795340a43bc1ada4`.
- Test/CMake commits: `fa29ef81bc0724517662372e7da30602c90dd761`, `26b56b9925827a0053d09f5f20cdfdf782798983`.


### 2026-12-27 — Guest property peer security-context resolution boundary

- Added `GuestPropertyPeerSecurityContextResolver`, an injected adapter that
  resolves a Guest SELinux domain from the authenticated VM instance and
  Host-kernel peer PID/UID/GID. The resolver must be backed by trusted
  per-VM Guest process/security metadata.
- `PosixGuestPropertyPeerCredentialProvider` continues to use
  `SO_PEERCRED` only for Host-kernel-authenticated PID/UID/GID. It does not
  use `SO_PEERSEC`: that option would report the Host peer security label,
  not the Guest process domain represented by this userspace runtime.
- When a resolver is injected, resolver failures and invalid labels fail
  closed. Labels must be non-empty, at most 256 printable ASCII bytes, and
  contain no whitespace/control characters. Without a resolver, the Guest
  security context remains empty; only explicit UID/GID policy entries can
  match.
- Extended peer-credential tests for successful Guest-domain resolution,
  resolver failure, and malformed-label rejection. Existing CMake target
  already registers `guest_property_peer_credentials_tests`.
- Updated `docs/development/GUEST_PROPERTY_CONTEXTS.md` with the trust
  boundary and production resolver requirements.
- Source commits: `2a9180970804da599f6d2c84648f7f5ea68acd25`,
  `1a5a0f381615f034f8952d268ddf2db3b4847487`,
  `2a2a60a374b5b90ad4c9dbf61fb589af4e04bce8`,
  `bd65c7886c94bde22657becd65a45a302a1e0a42`.
- Test/docs commits: `b42ee04480bd4516a589d98f0bd1fdd6b0633e68`,
  `24e76aae3969000b507e71c13877dc298eaf83f0`,
  `967d41c11424ccae046147442f7fa2e55523248a`.
- GitHub Actions run `52139653889` is in progress for the latest test commit.
  Do not mark this slice COMPILED or UNIT-TESTED until Debug/Release build
  and CTest complete successfully. Android NDK/device validation remains
  outstanding.
