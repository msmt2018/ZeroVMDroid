# Device-level VM isolation qualification

## 1. Qualification identity

Every test report must pin:

- Device manufacturer, product codename, SoC and silicon revision.
- Android build fingerprint, bootloader/firmware version and security patch.
- Host ACK/GKI manifest and project SHAs.
- Host kernel image, vendor module set, KMI and DTB/DTBO hashes.
- Hypervisor backend and exact UAPI version.
- Guest kernel, Guest DTB, GSI build fingerprint and partition metadata.
- Test harness version, test case ID, result and raw logs.

## 2. Three independent gates

1. **Presence:** device node, service, driver and firmware interface are present.
2. **Access:** the intended Host service/APK principal can use the documented API under enforcing SELinux and expected permissions.
3. **Functional:** a real Guest VM starts and all isolation tests pass.

Passing Presence does not imply Access; passing Access does not imply Functional.

## 3. Isolation test matrix

| Area | Positive test | Negative/security test |
|---|---|---|
| Hypervisor lifecycle | Create, pause, resume, destroy VM | Invalid handle, unauthorized caller, repeated destroy |
| Stage-2 | Map and unmap guest IPA ranges | Cross-VM GPA access and unmapped IPA fault |
| vCPU | Run/stop vCPU and recover exit reason | Invalid register state and teardown during run |
| Virtual interrupt | GIC init, IRQ injection, timer delivery and EOI | Unassigned interrupt injection and stale IRQ after destroy |
| Shared memory | Explicit share/lend, map, sync, reclaim | Range overflow, stale handle, use-after-revoke, cross-VM read |
| IOMMU/SMMU | Attach/detach domain and map DMA buffer | DMA outside mapped IOVA, stale mapping after teardown |
| Device reset | Reset and reassign supported device | DMA/IRQ leakage across VM ownership change |
| Binder boundary | Host service mediates approved operations | Guest cannot open Host Binder services or privileged FDs |
| Storage | Guest block isolation and snapshot consistency | Guest cannot address Host partitions |
| Lifecycle cleanup | Repeated create/destroy under memory pressure | No residual mappings, IRQs, FDs, pinned pages or work items |

Device passthrough remains disabled until IOMMU/SMMU domain isolation, interrupt routing, reset semantics, and teardown/recovery are demonstrated for the exact device.

## 4. Evidence required for acceptance

- Kleaf build logs and artifact SHA-256.
- Resolved Host and Guest .config files and their hashes.
- KMI ABI comparison and vendor module load report.
- DTB/DTBO validation and boot-chain compatibility report.
- Hypervisor backend capability report including actual ioctl/API results.
- Serial/early console logs and Guest boot milestone trace.
- Isolation negative-test logs and memory/IRQ cleanup measurements.
- Repeated stress runs and crash/recovery results.

## 5. Non-claims

A generic ACK GKI build is not a device Host kernel. A Guest kernel compile is not a booted Guest. A visible /dev/kvm, /dev/gunyah or /dev/gzvm node is not proof of access or isolation. No device is marked supported until all three gates and the negative isolation tests pass.
