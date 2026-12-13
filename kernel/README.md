# Kernel Source Workspace

ZeroVMDroid maintains two independent kernel build targets:

- `host-gki/`: physical Android Host GKI configuration, device profiles, patches and build wrappers.
- `guest-kernel/`: independent ARM64 Guest Kernel configuration, VirtIO/Binder settings, DTB and build wrappers.
- `ack/`: full Android Common Kernel/GKI repo checkout created by the Actions source-sync workflow.
- `references/`: separately synchronized kernel/AVF reference repositories.
- `source-lock/`: exact manifest and project revision records.

Host and Guest may share the same upstream ACK source revision, but must have independent configs, patch sets, output directories and validation. Binder is configured independently in each kernel; Host Binder and Guest Binder are separate IPC domains.

Run the manual workflow `Sync ACK/GKI kernel source trees` to create the complete source workspace. The full upstream tree is uploaded as a workflow artifact rather than copied into ordinary Git history. See [source sync guide](../docs/development/KERNEL_SOURCE_SYNC.md) and [dual GKI architecture](../docs/architecture/dual-gki-kernel-engine.md).
