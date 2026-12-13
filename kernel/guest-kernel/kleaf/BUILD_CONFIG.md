# Guest Kernel Kleaf configuration

Guest Kernel is a separate kernel build product, even when it is based on the same ACK manifest and upstream source revision as Host GKI. It runs inside the VM and must never be confused with the physical Host kernel.

## Baseline

- ACK manifest: `common-android16-6.12`
- Architecture: `aarch64` for the first Android GSI guest target.
- Kleaf entry point: `kernel/upstream/ack/common`.
- Expected upstream distribution target: `//common:kernel_aarch64_dist`; CI verifies target existence.
- Guest output: `out/guest-kernel/`.

## Configuration ownership

- `configs/base.fragment`: guest virtual platform requirements.
- `configs/device/`: per-hypervisor guest profiles (KVM/ARM, Gunyah, GenieZone) and page-size/interrupt variants.
- `dts/`: guest DT overlays and board-independent virtual platform descriptions.
- `patches/`: reviewed Guest-only changes.
- `source-lock/`: exact upstream source lock.

The first compile lane builds the upstream AArch64 Kleaf distribution target in a separate output directory. Guest-specific Kconfig fragments and DTBs are not claimed as integrated until a matching backend contract and supported Kleaf configuration target are selected. CI must archive the resolved .config and report missing guest symbols.

## Guest requirements

The eventual Guest profile must validate the chosen backend's virtual CPU, Stage-2 page-size contract, virtual GIC/timer, PSCI, VirtIO transports, console, block, RNG, network, Binder, filesystems and bootconfig. Host-only drivers and physical device passthrough must not be copied into the Guest configuration by default.

## Acceptance

1. Guest Kleaf build is independently invoked and archived.
2. Guest config is distinct from Host config and has its own hash.
3. Guest DTB/boot image matches the backend contract.
4. Guest boot smoke test passes before claiming Android GSI compatibility.
