# Module Dependency Graph

## Status

Target logical module graph. Reconcile it with the repository before creating Gradle modules. The audited root snapshot did not show a root Gradle settings file; full inventory remains pending.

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
 │         ├── graphics-api
 │         ├── graphics-display
 │         ├── graphics-session
 │         ├── graphics-frame
 │         ├── graphics-transport
 │         ├── graphics-buffer
 │         ├── graphics-sync
 │         ├── graphics-guest
 │         ├── graphics-host
 │         ├── graphics-compositor
 │         ├── graphics-capture
 │         └── graphics-diagnostics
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

- UI depends on stable VM/display APIs, never engine internals.
- GSI parsers are independent of Android UI and runtime execution.
- Engine core does not depend on Compose or Activity classes.
- Binder protocol definitions do not depend on the GSI importer.
- Graphics transport/protocol does not depend on a specific Android release profile.
- Version profiles depend on parsed facts and compatibility interfaces, not UI.
- Native code is exposed through a narrow JNI boundary with explicit ownership and error contracts.
- No module may access arbitrary host paths on behalf of Guest code.
- Each graphics and input operation carries VmInstanceId and session identity; no global current-VM Surface.
- Activity owns only transient Surface bindings. VM manager owns Guest Runtime lifecycle.
- Upstream mirrors remain research inputs until license and integration decisions are recorded.

## Build-system decision gate

Before adding modules, inspect settings, convention plugins, version catalog, NDK/CMake toolchain, ABI filters, minSdk/targetSdk and CI. Do not introduce a parallel root build system if an existing build is located elsewhere.
