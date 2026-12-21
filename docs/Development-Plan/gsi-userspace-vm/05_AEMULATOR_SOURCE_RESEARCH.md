# AEmulator Source Research

## Research status

Repository evidence confirms that ZeroVMDroid contains both `third_party/upstream/AEmulator-main/` and `third_party/upstream/AEmulator-Plus-main/`. The latter alone has at least 5,810 tree entries in the repository tree snapshot. The recursive tree API response is truncated; therefore no claim of complete file-by-file review is made in this initial baseline.

## Research targets

The source audit must distinguish the original AEmulator repository from AEmulator-Plus. Record exact upstream URL, commit/revision, local mirror provenance, license and modifications for each.

Priority subsystems:

1. Native ARM64 execution entry, register/context setup and Guest ELF loading.
2. Guest dynamic linker/Bionic compatibility and auxiliary vector/thread pointer behavior.
3. Syscall capture mechanism, seccomp filter, SIGSYS handler and syscall return path.
4. Process/thread creation, clone semantics, signal delivery, futex and memory mapping.
5. Binder client, Binder daemon, UAPI structures, transaction buffers, object translation, FD passing and death notification.
6. GSI analyzer/importer and filesystem readers.
7. Android init parser/planner and actual boot orchestration.
8. Guest GL implementation, protocol, transport, host decoder and buffer synchronization.
9. Gralloc and Android-version-specific adaptation.
10. Java/Kotlin-to-native call paths, lifecycle, error propagation and resource ownership.

## Evidence format

For every reviewed source file record:
- Repository-relative path and upstream revision.
- File role and exported symbols.
- Callers/callees and runtime call chain.
- Data structures and ABI assumptions.
- Threading and ownership model.
- Host kernel/API assumptions.
- Android-version assumptions.
- Error handling and failure modes.
- Tests and observed test coverage.
- License and reuse constraints.
- ZeroDroid reuse/adapt/reimplement decision with rationale.

## Required outputs

- Complete source tree manifest.
- Native execution call graph.
- Syscall capture sequence diagram.
- Binder transaction sequence diagram.
- Importer and init planning call graph.
- GL bridge frame path and synchronization map.
- File-by-file review ledger with reviewed/unreviewed status.

## Current conclusion

The presence of an upstream source mirror is verified. Its implementation behavior is not inferred from directory names or README claims. Detailed conclusions remain pending direct source inspection. GPL-3.0 and all transitive dependency obligations must be reviewed before copying or linking code into ZeroDroid.
