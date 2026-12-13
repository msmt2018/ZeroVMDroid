# Hypervisor and VM-isolation source map

The primary Linux-side implementation sources are in the complete ACK/GKI checkout at `kernel/upstream/ack/`. Do not create duplicate or forked copies of kernel subsystems in this directory.

| Isolation capability | Primary source location | Notes |
|---|---|---|
| KVM/ARM, EL2 entry and Stage-2 | `kernel/upstream/ack/common/arch/arm64/kvm/` | Host kernel + platform/firmware support required |
| ARM VGIC / virtual interrupt injection | `kernel/upstream/ack/common/arch/arm64/kvm/`, `drivers/irqchip/` | Must match GIC version and backend |
| IOMMU / ARM SMMU | `kernel/upstream/ack/common/drivers/iommu/` | Device assignment remains disabled until DMA isolation and reset are validated |
| Shared memory / DMA-BUF / dma-buf heaps | `kernel/upstream/ack/common/drivers/dma-buf/`, backend-specific drivers | Explicit ownership, pinning, mapping and teardown required |
| Gunyah Linux UAPI/driver | `kernel/upstream/ack/common/drivers/virt/gunyah/`, `include/uapi/linux/gunyah.h` (if present) | Separate from Gunyah EL2 hypervisor |
| Gunyah EL2 hypervisor | `virtualization/upstream/gunyah-hypervisor/` | ARM64 hypervisor source |
| Gunyah Resource Manager | `virtualization/upstream/gunyah-resource-manager/` | Root-VM policy and lifecycle service |
| Gunyah C Runtime | `virtualization/upstream/gunyah-c-runtime/` | Required runtime dependency for the Gunyah Resource Manager build |
| AVF / pVM firmware / Microdroid userspace references | `virtualization/upstream/aosp-virtualization/` | AOSP userspace/firmware components; not a generic GSI VM guarantee |
| GenieZone/GZVM | ACK/GKI kernel tree when present, plus device/OEM-provided sources | Do not invent a public source URL or map its UAPI onto KVM |

## Critical distinctions

- Stage-2 translation and virtual interrupt delivery are implemented by the selected Hypervisor/backend; a Guest kernel config cannot create these capabilities.
- IOMMU/SMMU is required for safe DMA isolation/device assignment where devices can DMA. It is not a substitute for Stage-2 CPU memory isolation.
- Shared memory must be explicitly granted, bounded, synchronized, and revoked after the final reference is released.
- ARMv7 is not a supported host target for this ARM64 GKI/EL2 pipeline. ARMv7 is tracked as a legacy userspace/guest ABI investigation only; no ARMv7 full Android GSI VM claim is made.
- Full upstream trees are stored as Actions artifacts using this repository-root layout. They are not committed into normal Git history because of their size, update cadence, and upstream licensing obligations. The workflow uploads a reproducible artifact; it does not mutate the repository's Git tree.
