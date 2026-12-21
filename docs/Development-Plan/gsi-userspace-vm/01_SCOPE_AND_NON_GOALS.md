# Scope and Non-Goals

## Supported inputs

- Official AOSP GSI artifacts.
- Official Google GMS GSI artifacts where publicly distributed.
- Raw GSI system images.
- Android sparse GSI images.
- Official GSI ZIP distribution artifacts.
- ext4 and EROFS images when present in supported official artifacts.
- Companion metadata that is part of, or officially associated with, a supported GSI artifact.
- OTA payload extraction only when the supported official distribution actually contains a payload.
- super/logical partition metadata and boot/init_boot images as conditional analysis inputs, not a promise to boot arbitrary factory packages.

## Explicit exclusions

- OEM factory firmware and device-specific vendor firmware.
- Recovery ROMs and recovery flash ZIPs.
- Odin packages.
- Fastboot factory packages.
- Arbitrary custom ROMs.
- Generic Linux root filesystems.
- x86/x86_64 and 32-bit guest ABI as initial targets.
- Requiring host root or a hardware virtualization device for the userspace backend.

## Runtime scope

The project must provide Guest-visible Linux/Android runtime semantics: process and thread identity, address spaces, signals, synchronization, file descriptors, virtual filesystem, credentials, syscall behavior, Binder, properties, shared memory, init, APEX, VINTF and the virtual device/HAL surface required by each qualified GSI.

A userspace Binder daemon is not a Unix-socket RPC substitute. It must implement the required Binder transaction, object, reference, buffer, thread-pool, FD-transfer and death-notification semantics.

## Compatibility policy

Android 8/8.1 are legacy targets and must not be assumed to share the Treble GSI boot model used by later releases. Android 9–18 are separate version profiles. Beta/preview artifacts and stable releases must be tracked separately. A profile is not a support claim until tested against a pinned artifact.

## Security boundaries

Guest root is virtual identity only. It must never grant host root, bypass host SELinux, expose arbitrary host paths, or permit unrestricted access to host device nodes. Guest files and credentials must be mediated by the host runtime.

## Deferred capabilities

Vulkan, advanced GPU features, recording, advanced peripheral passthrough and broad device-specific hardware compatibility are not prerequisites for the first execution proof. They remain separate milestones after basic Guest process and framework boot evidence.
