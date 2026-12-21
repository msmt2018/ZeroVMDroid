# Scope and Non-Goals

> Authoritative scope for the ZeroDroid userspace GSI runtime. Updated 2026-12-21.

## Supported inputs

- Official AOSP GSI and official Google GMS GSI artifacts where publicly distributed.
- ARM64 GSI images.
- Raw GSI system images, Android sparse images and official GSI ZIP distribution containers.
- ext4 and EROFS when present in a qualified artifact.
- Official companion metadata associated with a supported GSI.
- OTA payload extraction only when a supported official distribution contains a payload and a dedicated extractor is qualified.
- super/logical partition metadata and boot/init_boot artifacts as conditional analysis inputs, not a promise to boot arbitrary factory packages.

## Explicit exclusions

- OEM factory firmware, device-specific vendor firmware and OEM flash packages.
- Recovery ROMs, recovery flash ZIPs, Odin packages and Fastboot factory packages as installable firmware.
- Arbitrary custom ROMs and generic Linux root filesystems.
- x86/x86_64 and 32-bit Guest ABI as initial runtime targets.
- Vendor bootloader, kernel and physical-device driver adaptation.
- Claiming an independent Guest Kernel or hardware VM in the shared-kernel userspace runtime.

A ZIP is supported only as an official GSI distribution container, not because it happens to be a flashable ZIP.

## Runtime scope

The runtime must provide the Guest-visible semantics required by each qualified GSI: ARM64 ELF loading and Bionic/linker integration; process/thread identity; address-space and signal behavior; synchronization; FD lifecycle; VFS/path mediation; syscall dispatch; Binder-compatible IPC; properties; shared memory; init; APEX; VINTF; SELinux compatibility; virtual device/HAL services; graphics; display; input; storage and controlled network/audio bridges.

A userspace Binder daemon is not a Unix-socket RPC substitute. It must implement the required transaction, object, reference, buffer, thread-pool, FD-transfer and death-notification semantics.

## Compatibility policy

Android 8.0/8.1 are legacy targets and require independent analysis. Android 9–18 use version profiles rather than separate engine forks. Beta/preview and stable artifacts are tracked separately. A profile is not a support claim until tested against a pinned official artifact.

## Security boundaries

Guest root is virtual identity only. It never grants Host root, Host capabilities, SELinux bypass, arbitrary Host paths or unrestricted device-node access. Guest files and credentials are mediated by the Host runtime. ROM contents are untrusted data and are not executed on the Host during import.

## Deferred capabilities

Vulkan, advanced GPU features, camera passthrough, advanced peripherals, recording and broad device-specific hardware compatibility are not prerequisites for the first execution proof.

## Separate research track

A true Guest Kernel/Hypervisor implementation (AVF/KVM/Gunyah/GZVM or a software VMM) is a separate architecture with its own Guest kernel, boot artifacts, vCPU, memory, interrupt, timer, virtual device, Binder and security contracts. It must not be conflated with the userspace runtime.
