# Guest virtual hardware profiles

Guest profiles are keyed by the Hypervisor ABI, not by the physical phone's marketing name. The physical SoC profile selects which Guest profile can be hosted.

Initial profile families:

- `kvm-arm64/`: KVM/ARM userspace UAPI, PSCI, virtual GIC version, timer, IPA/page-size contract and VirtIO transport.
- `gunyah-arm64/`: Gunyah VM manager UAPI, resource handles, memory lend/share/reclaim semantics, doorbells/message queues and VirtIO transport.
- `gzvm-arm64/`: GenieZone/GZVM OEM UAPI and platform-specific VM lifecycle, only when source and device support are verified.
- `avf-microdroid/`: AVF-supported VM configuration only; not a generic Android GSI promise.

Each profile must include `profile.yaml`, `defconfig.fragment`, `guest.dts` or DT overlay, `bootconfig`, `virtio-devices.yaml`, and a backend ABI test plan.

Required fields include virtual CPU feature set, IPA bits, stage-2 granule, GIC version, virtual timer, PSCI conduit, memory ownership protocol, shared-memory granularity, VirtIO MMIO/PCI topology, console, block, network, RNG, input, display transport and snapshot support.

A Guest profile is accepted only after its resolved Kleaf .config and DTB are checked against the actual Host backend contract. Never copy Host physical drivers into the Guest by default.
