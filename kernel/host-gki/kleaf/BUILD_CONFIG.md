# Host GKI Kleaf configuration

Host GKI is the physical device kernel. It must match the exact device ACK/GKI branch, KMI generation, vendor modules, boot chain, DTB/DTBO and firmware contract.

## Baseline

- ACK manifest: `common-android16-6.12`
- Architecture: `aarch64` only for the initial GKI build lane.
- Kleaf entry point: the synced ACK checkout under `kernel/upstream/ack/common`.
- Expected upstream distribution target: `//common:kernel_aarch64_dist`; CI must verify that this target exists before invoking it.
- Host output is isolated under `out/host-gki/`.

## Configuration ownership

- `configs/base.fragment`: common Host-side requirements and policy notes.
- `configs/device/`: per-device defconfig fragments; never enable a driver merely because a node name exists.
- `patches/`: narrowly scoped, reviewed patches only.
- `source-lock/`: manifest and per-project SHA lock from source sync.

The initial build lane uses the upstream Kleaf target without silently rewriting the upstream defconfig. Device fragments are applied only after a device profile identifies the exact ACK branch and the Kleaf target's supported configuration mechanism. CI archives the resolved .config and checks required symbols. This avoids pretending a generic fragment has been compiled when it has not.

## Host-specific requirements

Host-only enablement is driven by real platform support: KVM/ARM or the device's native Gunyah/GenieZone interface, interrupt virtualization, IOMMU/SMMU, DMA isolation, memory sharing, and required vendor modules. Do not force EL2 ownership or Hypervisor options from userspace. Preserve SELinux enforcing and vendor KMI compatibility.

## Acceptance

1. Kleaf target exists and completes.
2. Config and toolchain provenance are archived.
3. KMI/vendor-module compatibility is reported separately.
4. No generic Host image is declared flashable without device-specific boot-chain validation.
