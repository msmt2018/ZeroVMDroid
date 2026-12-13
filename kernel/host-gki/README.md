# Host GKI Engine

Purpose: build and validate the Android kernel that boots on the physical ARM64 device.

Source baseline: ACK/GKI from `kernel/ack/common`, selected by the locked kernel manifest. Initial target manifest branch: `common-android16-6.12`.

This directory owns Host-only:
- Kconfig fragments and defconfig overlays;
- Host virtualization capability requirements (KVM/arm64 where platform-supported);
- device/SoC profiles and vendor module compatibility records;
- Host GKI patches, KMI/ABI checks and build wrappers;
- boot-chain integration notes.

It does not own Guest DTB, Guest VirtIO device models or Guest GSI partitions. Do not assume a generic GKI image can replace a device's vendor boot chain. Host GKI deployment is a device/ROM integration operation, not an operation performed by an ordinary APK.

Build output must be isolated under `out/host-gki/`. A successful compile is not evidence that a phone can boot the image or that its Hypervisor interface is accessible.
