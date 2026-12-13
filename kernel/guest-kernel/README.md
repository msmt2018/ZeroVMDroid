# Guest Kernel Engine

Purpose: build the independent ARM64 kernel executed inside the ZeroVMDroid virtual machine.

Source baseline: ACK/GKI source checkout under `kernel/ack/common`; initial target manifest branch: `common-android16-6.12`. Guest configuration, patches, DTB and output are independent from Host GKI.

Guest requirements are selected from the virtual machine contract:
- ARM64 Guest boot and memory layout;
- Guest Binder/Binderfs required by the target Android build;
- VirtIO MMIO initially: console, block, rng and net;
- Guest GIC/timer and device-tree description;
- ext4/EROFS/F2FS as required by imported partitions;
- Android init, dynamic partitions, SELinux and bootconfig support.

Build output must be isolated under `out/guest-kernel/`. Never reuse Host vendor modules as Guest drivers. Guest Binder is a separate kernel IPC domain and must not connect Guest processes to Host Binder services directly.

The Guest Kernel alone does not make a GSI bootable. A matching DTB, ramdisk, virtual device model, partition set, VINTF/HAL strategy and Native VMM backend are also required.
