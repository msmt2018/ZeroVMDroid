# Module Dependency Graph

> Target logical module graph for the ZeroDroid userspace GSI runtime. Updated 2026-12-21. Proposed module names are not proof of existing Gradle modules.

## Graph

    :app
     ├── :app-ui
     ├── :app-activity
     ├── :app-vm-manager
     └── :vm-control-api
          ├── :vm-instance
          ├── :vm-profile
          └── :vm-runtime
               ├── :engine-api
               │    ├── :engine-native-arm64
               │    ├── :engine-elf
               │    ├── :engine-linker
               │    ├── :engine-process
               │    ├── :engine-thread
               │    ├── :engine-memory
               │    ├── :engine-signal
               │    ├── :engine-fd
               │    └── :engine-syscall
               ├── :android-compat-api
               │    ├── :android-binder-uapi
               │    ├── :android-binder-protocol
               │    ├── :android-binder-daemon
               │    ├── :android-properties
               │    ├── :android-shared-memory
               │    ├── :android-logging
               │    ├── :android-init
               │    ├── :android-apex
               │    ├── :android-selinux
               │    └── :android-hal-compat
               ├── :virtual-device-api
               │    ├── :virtual-block
               │    ├── :virtual-network
               │    ├── :virtual-input
               │    ├── :virtual-audio
               │    └── :virtual-display
               └── :graphics-api
                    ├── :graphics-protocol
                    ├── :graphics-session
                    ├── :graphics-buffer
                    ├── :graphics-sync
                    ├── :graphics-transport
                    ├── :graphics-guest
                    ├── :graphics-host
                    └── :graphics-diagnostics

    :gsi
     ├── :gsi-artifact
     ├── :gsi-container
     ├── :gsi-sparse
     ├── :gsi-ext4
     ├── :gsi-erofs
     ├── :gsi-partition
     ├── :gsi-metadata
     ├── :gsi-vintf
     ├── :gsi-profile
     ├── :gsi-compatibility
     └── :gsi-instance-storage

    :platform
     ├── :platform-android
     ├── :platform-native
     └── :platform-testkit

## Dependency rules

- UI depends on stable control/instance/display APIs, never engine internals.
- GSI parsers are independent of Android UI and Guest execution.
- Engine core has no Activity or Compose dependency.
- Binder protocol does not depend on GSI importer or graphics.
- Graphics protocol does not depend on a specific Android release profile.
- Version profiles describe capability differences, not engine forks.
- JNI is narrow and explicit about ownership, cancellation and errors.
- Every cross-subsystem handle is tagged with VmInstanceId and session identity.
- No Guest path can access arbitrary Host paths.
- Upstream mirrors are research inputs, not automatic production dependencies.

## Native boundary

Use C++17 or newer, RAII, explicit ownership, bounded buffers and typed errors. JNI must release local references, check pending exceptions, attach/detach native-created threads correctly and avoid blocking the Android main thread. Shutdown ordering must be deterministic and idempotent.

## Build-system gate

Inspect the actual outer build root, settings, convention plugins, version catalog, NDK/CMake, ABI filters, minSdk/targetSdk and CI before adding modules. Embedded upstream Gradle/Soong roots are not the ZeroDroid root.

## Alternative backend

A future Guest Kernel/Hypervisor track must use separate modules such as vmm-api, vmm-core, backend-avf, backend-kvm, backend-gunyah, backend-gzvm, guest-kernel-artifacts and vmm-device-model. It is not a dependency of the userspace runtime by default.
