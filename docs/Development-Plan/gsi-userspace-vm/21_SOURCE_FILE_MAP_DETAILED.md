# ZeroDroid Detailed Source File Map

> This is the target implementation map, not an assertion that the listed production files already exist.
> Existing repository and upstream paths are marked separately. Update status only with repository evidence.

## 1. Status vocabulary

- EXISTING-DOC: planning or audit document exists.
- UPSTREAM-REF: imported source mirror; not automatically reusable production code.
- TARGET: proposed ZeroDroid implementation path.
- AUDITED: source-level review exists for the exact upstream file.
- IMPLEMENTED / TESTED / QUALIFIED: use only after code and test evidence.

## 2. Proposed project tree

### 2.1 Application and VM control plane

| Target path | Responsibility | Depends on |
|---|---|---|
| app/src/main/java/com/zerodroid/app/ZeroDroidApplication.kt | Application initialization and dependency graph | platform-android |
| app/src/main/java/com/zerodroid/app/ui/ | Compose screens, navigation and state rendering | vm-control-api |
| app/src/main/java/com/zerodroid/app/vm/VirtualMachineActivity.kt | One presentation Activity per display task | graphics-api, vm-control-api |
| app/src/main/java/com/zerodroid/app/vm/GuestDisplaySurface.kt | Surface lifecycle adapter | graphics-api |
| app/src/main/java/com/zerodroid/app/vm/GuestInputRouter.kt | Motion/key input mapping | virtual-input |
| app/src/main/java/com/zerodroid/app/vm/VmViewModel.kt | UDF StateFlow orchestration | vm-control-api |
| vm-control-api/src/main/kotlin/com/zerodroid/vm/api/ | Public lifecycle and capability contracts | vm-instance |
| vm-manager/src/main/kotlin/com/zerodroid/vm/manager/ | Registry, lifecycle coordinator, quota and recovery metadata | vm-runtime |
| vm-instance/src/main/kotlin/com/zerodroid/vm/instance/ | VmInstanceId, config, state and ownership model | engine-api, gsi-profile |
| vm-runtime/src/main/kotlin/com/zerodroid/vm/runtime/ | Per-instance runtime composition and shutdown order | engine-api, android-compat-api |

### 2.2 GSI import and analysis

| Target path | Responsibility | Depends on |
|---|---|---|
| gsi-artifact/src/main/kotlin/com/zerodroid/gsi/artifact/ | Artifact identity, source, hash and manifest | platform-native |
| gsi-container/src/main/kotlin/com/zerodroid/gsi/container/ | ZIP/container parsing and safe extraction | gsi-artifact |
| gsi-sparse/src/main/kotlin/com/zerodroid/gsi/sparse/ | Android sparse header/chunk parser | gsi-artifact |
| gsi-ext4/src/main/kotlin/com/zerodroid/gsi/ext4/ | ext4 superblock, inode, extent and read-only reader | gsi-artifact |
| gsi-erofs/src/main/kotlin/com/zerodroid/gsi/erofs/ | EROFS superblock, inode and read-only reader | gsi-artifact |
| gsi-partition/src/main/kotlin/com/zerodroid/gsi/partition/ | GPT/super/logical partition metadata | gsi-artifact |
| gsi-metadata/src/main/kotlin/com/zerodroid/gsi/metadata/ | build.prop, API, ABI, fingerprint and flavor | filesystem readers |
| gsi-vintf/src/main/kotlin/com/zerodroid/gsi/vintf/ | Manifest/matrix parsing and compatibility facts | gsi-metadata |
| gsi-profile/src/main/kotlin/com/zerodroid/gsi/profile/ | Android 8–18 version profiles | gsi-metadata, gsi-vintf |
| gsi-compatibility/src/main/kotlin/com/zerodroid/gsi/compatibility/ | Capability report and explicit blockers | gsi-profile |
| gsi-instance-storage/src/main/kotlin/com/zerodroid/gsi/storage/ | Read-only base image, per-instance writable layer and quota | vm-instance |

### 2.3 Native execution engine

| Target path | Responsibility | Depends on |
|---|---|---|
| engine-api/src/main/kotlin/com/zerodroid/engine/api/ | Engine contracts and typed errors | none |
| engine-native-arm64/src/main/cpp/entry/ | ARM64 entry/trampoline and ABI boundary | engine-api |
| engine-native-arm64/src/main/cpp/runtime/ | Native runtime bootstrap and teardown | engine-api |
| engine-elf/src/main/cpp/elf/ | ELF validation, PT_LOAD mapping and auxv | platform-native |
| engine-linker/src/main/cpp/linker/ | Guest linker handoff and linker compatibility | engine-elf |
| engine-process/src/main/cpp/process/ | Guest process table and exec lifecycle | engine-api, engine-fd |
| engine-thread/src/main/cpp/thread/ | Guest thread identity, clone policy and TLS contract | engine-process |
| engine-memory/src/main/cpp/memory/ | Guest address-space access and mapping registry | engine-api |
| engine-signal/src/main/cpp/signal/ | Signal ABI and SIGSYS dispatch | engine-thread |
| engine-fd/src/main/cpp/fd/ | Unified per-instance FD registry and lifecycle | engine-api |
| engine-syscall/src/main/cpp/syscall/ | Syscall table, classification and dispatch | engine-memory, engine-fd |

### 2.4 Android compatibility runtime

| Target path | Responsibility | Depends on |
|---|---|---|
| android-binder-uapi/src/main/ | Binder ioctl and structure definitions per target kernel ABI | platform-native |
| android-binder-protocol/src/main/ | Versioned transaction wire contract | android-binder-uapi |
| android-binder-daemon/src/main/cpp/ | Binder node/ref/transaction/buffer/looper engine | android-binder-protocol |
| android-binder-daemon/src/main/cpp/fd/ | Binder FD transfer and ownership | engine-fd |
| android-properties/src/main/ | Guest property area and property service | engine-memory |
| android-shared-memory/src/main/ | ashmem/memfd compatibility and region lifecycle | engine-memory, engine-fd |
| android-logging/src/main/ | Guest log transport and filtering | android-compat-api |
| android-init/src/main/ | RC parser, action/trigger/service state machine | android-properties |
| android-apex/src/main/ | APEX metadata/mount/startup compatibility | android-init |
| android-selinux/src/main/ | Guest-visible SELinux compatibility and policy facts | gsi-profile |
| android-hal-compat/src/main/ | Versioned virtual HAL/service contracts | gsi-vintf, virtual-device-api |

### 2.5 Virtual devices and graphics

| Target path | Responsibility | Depends on |
|---|---|---|
| virtual-device-api/src/main/ | Device service contracts | vm-instance |
| virtual-block/src/main/ | Guest block/file-backed storage adapter | gsi-instance-storage |
| virtual-network/src/main/ | Guest network proxy and policy | platform-android |
| virtual-input/src/main/ | Input event transport and device model | vm-instance |
| virtual-audio/src/main/ | Audio bridge and stream lifecycle | platform-android |
| virtual-display/src/main/ | Display mode/geometry and presentation metadata | graphics-api |
| graphics-api/src/main/ | GraphicsSession, display and renderer contracts | vm-instance |
| graphics-protocol/src/main/ | Versioned frame/buffer/fence protocol | graphics-api |
| graphics-session/src/main/ | Per-instance session lifecycle | graphics-api |
| graphics-buffer/src/main/ | Buffer metadata, handle registry and ownership | graphics-protocol |
| graphics-sync/src/main/ | Acquire/release fence and synchronization | graphics-buffer |
| graphics-transport/src/main/ | Shared-memory/socket/FD transport adapters | graphics-protocol |
| graphics-guest/src/main/cpp/ | Guest GL command encoder/adapter | graphics-protocol |
| graphics-host/src/main/cpp/ | Host EGL/GLES renderer and resource manager | graphics-protocol |
| graphics-diagnostics/src/main/ | Frame timing, drops and resource traces | graphics-session |

### 2.6 Platform and test support

| Target path | Responsibility |
|---|---|
| platform-android/src/main/ | Android API wrappers and permission-aware host adapters |
| platform-native/src/main/cpp/ | Common RAII, safe I/O, hashing and diagnostics |
| platform-testkit/src/test/ | Fake host services, fixtures and deterministic runtime tests |
| each module src/test/ | Unit/property/fuzz tests for module contracts |
| integration-tests/ | GSI import, boot, graphics, lifecycle and multi-instance suites |
| tools/source-audit/ | Upstream inventory, blob deduplication, license and audit-status tooling |

## 3. Existing upstream source anchors

### AEmulator / AEmulator-Plus

- third_party/upstream/AEmulator-main/native/guest64/<release>/run64.c
- third_party/upstream/AEmulator-main/native/guest64/<release>/bclient.c
- third_party/upstream/AEmulator-main/native/guest64/<release>/binderd.c
- third_party/upstream/AEmulator-main/native/guestshim/
- third_party/upstream/AEmulator-main/native/hostjni/
- third_party/upstream/AEmulator-main/native/glbridge/
- third_party/upstream/AEmulator-main/native/glbuf/
- third_party/upstream/AEmulator-main/native/glroute/
- third_party/upstream/AEmulator-main/native/glsplit/
- third_party/upstream/AEmulator-Plus-main/native/guest64/
- third_party/upstream/AEmulator-Plus-main/native/aemu_selinux/
- third_party/upstream/AEmulator-Plus-main/native/selinux64_state.h
- third_party/upstream/AEmulator-Plus-main/native/glbridge/
- third_party/upstream/AEmulator-Plus-main/native/archive/
- third_party/upstream/AEmulator-Plus-main/native/allocsvc/

The AEmulator versioned directories must be enumerated from the actual imported tree. The <release> notation above is a path pattern, not a literal directory.

### Android/AOSP and virtualization references

- android-system-core: init, property, linker-adjacent and Android userspace behavior references.
- native and native-refs_heads_main-libs-binder: Binder userspace libraries and protocol references.
- kernel-binder and android-common-kernel: Binder UAPI/kernel behavior references.
- android-virtualization-framework and crosvm: separate Guest Kernel/AVF research only.
- libvintf and sepolicy: VINTF and SELinux compatibility references.
- mkbootimg, avb, payload-dumper-go, e2fsprogs, erofs-utils and f2fs-tools: artifact and filesystem references.
- gfxstream, mesa, virglrenderer and swiftshader: graphics research; do not assume direct drop-in compatibility.

## 4. Existing focused audit evidence

AUDITED source-level areas:
- AEmulator-Plus native/guest64/37/run64.c: selected seccomp/SIGSYS, syscall, process/thread, exec/ELF and FD paths.
- AEmulator-Plus native/guest64/37/start.S and baseline start.S: ARM64 entry and ABI.
- AEmulator-Plus bclient.c and binderd.c: selected Binder client/daemon structures.
- AEmulator-Plus glbridge guest.c/host.c: selected GL command bridge.
- AEmulator-Plus aemu_selinux/src/aemuseld.c and related policy state.
- P14 FD audit includes kfeat.h and Binder client/daemon FD interactions.

Audit reports are source-level findings, not runtime proof. Consult the corresponding P09–P14 audit documents for exact blob SHAs, line evidence and limitations.

## 5. Mandatory file-level audit record

For each upstream file, record:
1. Snapshot, upstream repository, revision, path, blob SHA and license.
2. File type and whether source/generated/binary/test/documentation.
3. Public symbols, data structures, syscalls, protocol and ABI contracts.
4. Callers, callees, build target and external dependencies.
5. Resource ownership, threading, synchronization and teardown.
6. Security boundaries, malformed-input handling and failure behavior.
7. Android-version assumptions and differences across duplicate blobs.
8. Reuse classification: reference-only, adapt, clean-room reimplement, not relevant.
9. Target ZeroDroid file/module mapping.
10. Audit state, test state and unresolved questions.

## 6. Status and remaining work

The 1,797 unique AEmulator blob count is a deduplicated content inventory, not a completed audit count. Full source audit remains open. Next audit domains include Bionic/linker, Binder full protocol, graphics buffers/fences, init/property/APEX, filesystem and image readers, JNI/build integration, lifecycle and tests. Complete manifests and per-file evidence must be generated before claiming the entire upstream tree audited.


## 7. First ZeroDroid native implementation

The following paths now exist as ZeroDroid-owned source under `userspace-engine/`:

| Actual path | Responsibility | Status |
|---|---|---|
| `userspace-engine/CMakeLists.txt` | Standalone C++17 library and CTest build | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/engine_types.h` | Runtime, error, FD and syscall ABI-neutral types | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_fd_table.h` | Per-instance Guest FD ownership API | SOURCE-WRITTEN |
| `userspace-engine/src/guest_fd_table.cpp` | FD install, duplicate, lookup, close and teardown | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_file_reader.h` | Bounded absolute-path Guest VFS reader contract for PT_INTERP | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_process.h` | Guest process state, transactional exec and interpreter ownership contract | SOURCE-WRITTEN |
| `userspace-engine/src/guest_process.cpp` | ELF/stack candidate construction, atomic image replacement and execution gate | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_initial_stack.h` | argv/envp/auxv initial-stack data contract | SOURCE-WRITTEN |
| `userspace-engine/src/guest_initial_stack.cpp` | bounded stack layout, 16-byte alignment and AT_RANDOM generation | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_linker.h` | Dynamic metadata, dependency and symbol resolver contracts | SOURCE-WRITTEN |
| `userspace-engine/src/guest_linker.cpp` | PT_DYNAMIC parsing and bounded AArch64 RELA relocation | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/runtime_instance.h` | Runtime instance configuration and lifecycle | SOURCE-WRITTEN |
| `userspace-engine/src/runtime_instance.cpp` | Runtime lifecycle state machine | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/syscall_dispatcher.h` | Explicit syscall handler registry | SOURCE-WRITTEN |
| `userspace-engine/src/syscall_dispatcher.cpp` | Fail-closed syscall dispatch | SOURCE-WRITTEN |
| `userspace-engine/tests/engine_tests.cpp` | Native smoke tests | SOURCE-WRITTEN |

These files are a foundation only. They do not yet execute Guest ARM64 code,
trap syscalls, load GSI files, boot Android, implement Binder or render a Guest
display. See
[`22_USERSPACE_ENGINE_IMPLEMENTATION_STATUS.md`](22_USERSPACE_ENGINE_IMPLEMENTATION_STATUS.md)
for exact implementation limits and the next gates.


## 7. First ZeroDroid native implementation

The following actual paths now exist as ZeroDroid-owned C++ source under
`userspace-engine/`. Their state is SOURCE-WRITTEN until CI evidence is
recorded; they are not yet a running Guest execution engine.

| Actual path | Responsibility | State |
|---|---|---|
| `userspace-engine/CMakeLists.txt` | Standalone C++17 library and CTest build | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/engine_types.h` | Runtime, error, FD and syscall types | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_fd_table.h` | Per-instance Guest FD ownership API | SOURCE-WRITTEN |
| `userspace-engine/src/guest_fd_table.cpp` | FD install, duplicate, lookup, close and teardown | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/runtime_instance.h` | Runtime configuration and lifecycle | SOURCE-WRITTEN |
| `userspace-engine/src/runtime_instance.cpp` | Runtime lifecycle state machine | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/syscall_dispatcher.h` | Explicit syscall handler registry | SOURCE-WRITTEN |
| `userspace-engine/src/syscall_dispatcher.cpp` | Fail-closed syscall dispatch | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_memory.h` | Move-only Guest mapping ownership and bounded access | SOURCE-WRITTEN |
| `userspace-engine/src/guest_memory.cpp` | mmap/mprotect/munmap implementation | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_elf_loader.h` | ELF load configuration and image result | SOURCE-WRITTEN |
| `userspace-engine/src/guest_elf_loader.cpp` | ELF64 ET_DYN validation and PT_LOAD loader | SOURCE-WRITTEN |
| `userspace-engine/include/zerodroid/userspace_engine/guest_arm64_abi.h` | ARM64 register and initial-stack ABI types | SOURCE-WRITTEN |
| `userspace-engine/src/guest_arm64_abi.cpp` | AArch64 Host gate and entry validation | SOURCE-WRITTEN |
| `userspace-engine/tests/engine_tests.cpp` | Runtime, FD, memory and synthetic ELF tests | SOURCE-WRITTEN |
| `userspace-engine/README.md` | Build and execution boundary | SOURCE-WRITTEN |

See `22_USERSPACE_ENGINE_IMPLEMENTATION_STATUS.md` for exact loader
limitations, verification evidence and next gates.


## 8. Guest ELF object graph loader

The native source now includes `userspace-engine/include/zerodroid/userspace_engine/guest_object_graph.h` and `userspace-engine/src/guest_object_graph.cpp`. The loader recursively discovers `DT_NEEDED` entries through the injected `GuestFileReader`, resolves plain library filenames only under configured absolute Guest library directories, de-duplicates objects by resolved Guest path, terminates dependency cycles through in-progress object identity, and enforces object-count, recursion-depth, per-file and aggregate-byte limits. It builds a candidate graph whose RAII-owned ELF mappings are discarded on any failure. This stage does not yet perform cross-object symbol lookup, graph-wide relocations, SONAME aliasing, Android linker namespace policy or Bionic symbol-version handling. It is not yet integrated into `GuestProcess::exec`.


## 9. GNU Hash and GuestProcess object graph integration

`GuestLinker` now records `DT_GNU_HASH` and derives a bounded dynamic symbol count by validating the GNU hash header, bloom/bucket arrays, bucket indices and terminating chain words against readable `PT_LOAD` memory. SysV `DT_HASH` and GNU hash counts are reconciled conservatively, and the dynamic symbol table range is checked before relocation processing.

`GuestProcess::Image` now owns the executable `GuestObjectGraph` and optional interpreter graph. `exec()` resolves the executable dependency graph through the injected `GuestFileReader`, loads the interpreter and its dependency graph, rejects nested `PT_INTERP`, relocates each candidate object using the supplied external resolver, builds the initial stack, and commits the complete candidate image only after all stages succeed. A missing dependency or relocation failure leaves the prior committed image intact. Cross-object symbol scope is not yet implemented; the resolver remains caller-provided, so this is not yet a complete Android dynamic linker.


## 10. Graph-scoped dynamic symbol lookup

`GuestLinker::resolve_symbol()` now searches an ordered `GuestLoadedObject` scope using GNU Hash first and SysV ELF Hash as fallback. It bounds symbol indices by the validated dynamic symbol count, validates symbol/string reads against readable `PT_LOAD` memory, ignores undefined/local/hidden/internal and unsupported IFUNC entries, handles absolute symbols, and gives strong definitions precedence over the first weak definition in scope. `GuestProcess::exec()` builds a resolver over the executable graph, interpreter graph, then the optional caller resolver, and applies it to relocations for both graphs. Symbol versioning, GNU unique semantics, TLS symbols, IFUNC, COPY relocations, Android namespace visibility and Bionic-specific lookup rules remain unsupported.

## 10. Android linker namespace foundation

The current native object graph implementation has explicit namespace configuration in
`userspace-engine/include/zerodroid/userspace_engine/guest_object_graph.h` and
`userspace-engine/src/guest_object_graph.cpp`. It supports namespace-local ordered search paths, explicit direct namespace links,
namespace-qualified object identity, per-object visible-object indices used by
GuestProcess relocation, per-link exported-library allowlists, SONAME aliases,
permitted paths, and a bounded Bionic-style `isolated` path-access switch. It does
not yet parse Android linkerconfig files or implement every Bionic namespace rule,
Android-version-specific defaults, anonymous namespace behavior, ASan path overrides,
or complete `dlopen` pathname semantics.


## 11. ELF version hash and weak-version propagation

- `guest_linker.h` defines the resolver contract with version name, exact ELF version hash and weak-version requirement metadata.
- `guest_linker.cpp` extracts `vna_hash` and `vna_flags` from the consumer's validated version requirement. Provider symbol lookup matches the version name and exact `vd_hash`.
- Missing symbols under `VER_FLG_WEAK` may resolve to the relocation addend. Non-missing resolver errors remain fatal.
- `guest_process.cpp` forwards version hash and weak-version metadata through primary namespace scope, secondary interpreter/executable scope and external resolver fallback.
- `engine_tests.cpp` covers hash mismatch and weak-version fallback.
- CI for this change is pending; consult the verification record in `22_USERSPACE_ENGINE_IMPLEMENTATION_STATUS.md`.

### Native linker dependency search update

`userspace-engine/src/guest_object_graph.cpp` resolves ELF RPATH/RUNPATH directories during recursive `DT_NEEDED` loading. `$ORIGIN` and `${ORIGIN}` are supported; unknown tokens, empty components and root-escaping paths fail closed. RUNPATH supersedes the same object's RPATH and is not inherited; RPATH is propagated to descendant dependency loads. For isolated namespaces, the resolved candidate's containing directory must exactly match a `search_paths` entry or be under `permitted_paths`; search paths do not grant subdirectory access. Non-isolated namespaces retain permitted-root validation for expanded dynamic directories (falling back to `search_paths` when `permitted_paths` is empty); isolation additionally limits candidate directories to exact search paths or permitted subtrees. Tests are in `userspace-engine/tests/engine_tests.cpp`. This remains a bounded model, not full Bionic linker behavior.


### Native linker namespace export policy

- `userspace-engine/include/zerodroid/userspace_engine/guest_object_graph.h`: `GuestLinkerNamespaceConfig::linked_namespace_libraries` defines per-link exported library names; `GuestLoadedObject::namespace_visible_names` records filename, SONAME and dependency aliases used for visibility checks.
- `userspace-engine/src/guest_object_graph.cpp`: validates namespace export policies, gates cross-namespace dependency and SONAME lookup, and filters relocation symbol scopes by explicit exported names.
- `userspace-engine/tests/engine_tests.cpp`: positive explicit-export and negative missing-export namespace graph tests.


### Namespace export and permitted-path policy

- `userspace-engine/include/zerodroid/userspace_engine/guest_object_graph.h`: `GuestLinkerNamespaceConfig::linked_namespace_libraries` defines per-link exported library names; `permitted_paths` defines additional subdirectory roots for isolated namespace library access; it does not fall back to `search_paths`.
- `userspace-engine/src/guest_object_graph.cpp`: namespace export allowlists gate cross-namespace dependency/SONAME visibility; isolated namespace candidates are checked against exact search directories and permitted subtrees.
- `userspace-engine/tests/engine_tests.cpp`: covers explicit vendor/APEX exports, denied unexported dependencies, permitted dynamic paths outside default search paths, and denied paths outside permitted roots.


### Isolated namespace path-access semantics

`GuestLinkerNamespaceConfig::isolated` defaults to `false`. When true, `read_from_namespace()` skips candidate directories unless the directory is an exact configured `search_paths` entry or is equal to/under a configured `permitted_paths` root. RPATH/RUNPATH parsing itself only normalizes paths; access is decided against the resulting candidate directory. The test matrix covers exact search path, allowed permitted subtree, denied search-path descendant, and non-isolated behavior.
