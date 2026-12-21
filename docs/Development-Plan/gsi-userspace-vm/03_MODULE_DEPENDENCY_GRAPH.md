# Module Dependency Graph

## Status

Target module graph. Reconcile it with the repository before creating Gradle modules. The current repository root does not expose a root Gradle settings file in the audited tree snapshot.

## Logical modules

```text
app
 ├── vm-api
 ├── vm-manager
 ├── vm-instance
 ├── vm-runtime
 │    ├── engine-api
 │    │    ├── engine-native-arm64
 │    │    ├── engine-elf
 │    │    ├── engine-process
 │    │    ├── engine-thread
 │    │    ├── engine-memory
 │    │    ├── engine-signal
 │    │    ├── engine-fd
 │    │    └── engine-syscall
 │    ├── android-compat
 │    │    ├── binder-uapi
 │    │    ├── binder-protocol
 │    │    ├── binder-daemon
 │    │    ├── properties
 │    │    ├── shared-memory
 │    │    ├── init
 │    │    ├── apex
 │    │    ├── selinux
 │    │    └── hal
 │    ├── virtual-hardware
 │    └── graphics
 └── gsi
      ├── artifact
      ├── sparse
      ├── ext4
      ├── erofs
      ├── partition
      ├── analyzer
      ├── profile
      └── instance-storage
```

## Dependency rules

- UI depends on stable VM and display APIs, never on engine internals.
- GSI parsers are independent of Android UI and runtime execution.
- Engine core does not depend on Compose or Activity classes.
- Binder protocol definitions do not depend on the GSI importer.
- Graphics transport/protocol does not depend on a specific Android release profile.
- Version profiles depend on parsed facts and compatibility interfaces, not on UI.
- Native code is exposed through a narrow JNI boundary with explicit ownership and error contracts.
- No module may access arbitrary host paths on behalf of Guest code.
- Upstream source mirrors remain research inputs until a license and integration decision is recorded.

## Build-system decision gate

Before adding Gradle modules, inspect current settings, convention plugins, version catalog, NDK/CMake toolchain, ABI filters, minSdk/targetSdk and CI workflows. Do not introduce a parallel root build system if an existing build is present in a different subdirectory or generated workflow.
