# ZeroVMDroid 双 GKI 内核引擎架构

> 状态：架构基线与实施计划；不是内核已构建或 VM 已启动的证明。
> 术语：Host GKI 与 Guest Kernel Engine 是 ZeroVMDroid 的两个独立内核工程。GKI/ACK 是源码、配置、KMI 和构建体系；Binder 是 Android IPC 内核子系统，不是虚拟化引擎。

## 1. 目标与边界

ZeroVMDroid 维护两个独立的 ARM64 内核交付目标：

1. **Host GKI Engine**：运行在物理 Android 设备上。承担宿主调度、内存、真实设备驱动和平台已提供的虚拟化能力。只有设备内核、固件、EL2、驱动和权限实际支持时，才能提供 KVM/pKVM 或厂商 Hypervisor 接口。
2. **Guest Kernel Engine**：运行在 VM 内部。负责 Guest Linux/Android 启动、Guest Binder、Guest 文件系统、VirtIO/虚拟设备驱动、Android init 与 GSI 运行。
3. **Native VMM Runtime**：用户态 VM 管理与设备模型，不是第三套内核。负责后端适配、Guest 工件装载、vCPU/内存/设备生命周期和诊断。

两套内核都以 Android Common Kernel (ACK) / GKI 源码体系作为首选基础，但分别维护配置、补丁、构建输出和测试。它们可以从同一 ACK manifest checkout 构建，不需要复制两份数 GB 的相同上游源代码。Host 与 Guest 的构建隔离由独立配置片段、patch set、out/dist 目录和 lock 文件保证。

## 2. 双内核关系

| 维度 | Host GKI | Guest Kernel |
|---|---|---|
| 运行位置 | 物理 Android 手机 | VM 内 |
| 源码基线 | ACK/GKI | ACK/GKI |
| 主基线 | manifest branch `common-android16-6.12` | 初期同一 manifest branch，独立 Guest 配置 |
| 主要职责 | Host 平台、KVM/Hypervisor 接口、Stage-2、调度、IOMMU、真实设备 | ARM64 Guest boot、Binder、VirtIO、Guest 文件系统和 Android |
| Binder | 宿主 Android Binder 域 | Guest 自己的 Binder 域 |
| 配置输出 | Host defconfig/fragments、设备适配 | Guest defconfig/fragments、虚拟设备配置 |
| 构建输出 | 独立 Host Image/modules/dist | 独立 Guest Image/modules/DTB/dist |
| 版本兼容 | Host KMI、vendor modules、boot chain | Guest GSI、VINTF、Guest HAL、VirtIO contract |

### Binder 的隔离要求

Host Binder 与 Guest Binder 是两个不同内核实例中的 IPC 域。Guest Android Framework 必须使用 Guest Kernel Binder 驱动和 Guest Binder context；不得将 Guest 进程直接接入 Host Binder context。Host 与 Guest 控制面使用受控 Binder IPC（若系统服务可用）、Unix socket/vsock 或项目自定义 RPC，不能把自定义 socket 伪装成 Binder ioctl ABI。

## 3. Host GKI Engine 子系统

- ACK/GKI ARM64 kernel baseline、Kleaf/Bazel、KMI/ABI。
- KVM/arm64 能力探测；GIC/VGIC、Stage-2、Generic Timer。
- Guest RAM、memory slots、共享内存授权和回收。
- IOMMU/SMMU、DMA 隔离能力审计；初期禁止任意物理设备直通。
- Host Binder、SELinux、设备节点权限、内核模块与厂商 KMI 匹配。
- 设备启动链：boot、vendor_boot、init_boot、dtbo、vbmeta、DTB、vendor_dlkm/system_dlkm 和 firmware。
- 诊断：trace、dmesg、KVM/Hypervisor capability report、崩溃和资源泄漏。

**不可承诺：** Root 或 APK Hook 不能凭空创建 EL2、KVM 驱动或 Gunyah/GZVM。检测到 /dev/kvm、/dev/gunyah 或 /dev/gzvm 只是初筛；必须验证权限、ABI、固件、VM/vCPU/内存/IRQ 实际创建能力。

## 4. Guest Kernel Engine 子系统

- ARM64 Guest entry、异常向量、页表、内存布局、DTB 和 bootconfig。
- Guest Binder/Binderfs（按目标 Android 配置）。
- VirtIO MMIO 起步：console、block、rng、net；后续 input、GPU、audio。
- ext4/EROFS/F2FS 等目标 GSI 所需文件系统支持。
- Android first-stage init、dynamic partitions、SELinux、property service、servicemanager、zygote 和 system_server。
- Guest 设备描述：CPU、RAM、GIC、timer、console、VirtIO、reserved-memory。
- 独立 Guest config、补丁和构建输出；不混入 Host vendor modules。

## 5. VMM 与后端边界

统一上层 Backend API，但每种 Hypervisor 保留独立原生 ABI：

- KVM Backend → Linux KVM UAPI。
- Gunyah Backend → Gunyah UAPI / Resource Manager / firmware。
- GZVM Backend → MediaTek GenieZone UAPI / firmware。
- AVF Backend → 设备正式开放且应用获准使用的 AVF API。

Backend 最小能力：probe、queryCapabilities、createVm、allocateGuestMemory、createVcpu、runVcpu、stopVcpu、configureInterruptController、injectInterrupt、destroyVm。错误必须区分节点缺失、权限拒绝、ABI 不匹配、固件缺失、EL2 不可用和 Guest 启动失败。

## 6. 免 Root 运行模型

普通 APK 只负责调用设备正式开放的 VM API，或通过 OEM/系统预装的 Host Service 请求 VM 操作。普通 APK 不得假设可加载内核模块、修改 Host GKI、访问任意 /dev 节点或调用 AVF System API。若系统没有授权 VM 接口，则只能进入明确标记的用户态兼容模式，不能宣称完整 GSI VM 已运行。

推荐交付：
- Standalone APK：无 Root 客户端，检测并使用可访问的 AVF/Hypervisor 服务。
- Host Integration：OEM/ROM 集成 Host Service、SELinux domain、权限和 Native VMM。
- Root/debug 设备仅作为开发测试环境，不作为免 Root 产品成立条件。

## 7. GSI 启动链

```text
ROM/GSI Import
  -> partition / AVB / VINTF analysis
  -> match Guest Kernel + DTB + ramdisk + vendor contract
  -> create read-only base disks + per-VM CoW userdata
  -> Native VMM creates VM / Guest RAM / vCPU / IRQ / timer
  -> load Guest Kernel + DTB + ramdisk + bootconfig
  -> Guest early boot
  -> first-stage init / dynamic partitions
  -> SELinux / second-stage init / Guest Binder
  -> servicemanager / zygote / system_server
  -> SurfaceFlinger / display / input
  -> Android Launcher
```

只有达到实际 Launcher、输入、显示、存储和网络测试，才可标记为完整 GSI 可交互。

## 8. 版本策略

- Host 与 Guest 首个共同基线：ACK manifest branch `common-android16-6.12`。
- Android 17 / 6.18：独立评估分支，不能直接替换 6.12；需要单独构建、配置和 KMI 验证。
- Host GKI 与 Guest Kernel 可共享上游源码 revision，但不能共享 build output、defconfig 或 KMI 结论。
- 每次同步保存 repo manifest lock、各 project commit、toolchain 版本和 SHA-256。
- 不将跨 Android/LTS 分支的 KMI 视为兼容。

## 9. 分阶段验收

| 阶段 | 交付 | 验收 |
|---|---|---|
| K0 | ACK manifest + Kleaf 完整源码 | repo sync 成功，manifest lock 完整 |
| K1 | Host GKI 配置和构建 | ARM64 Image/modules/dist 构建成功，KMI 报告生成 |
| K2 | Guest Kernel 配置和构建 | Guest Image/DTB/modules 独立构建成功 |
| K3 | 最小 VMM backend | VM、Guest RAM、vCPU、console、IRQ/timer 测试 |
| K4 | Guest Android 启动 | init、Binder、zygote、system_server 逐级通过 |
| K5 | GSI 可交互 | SurfaceFlinger、Launcher、输入、存储和网络通过 |
| K6 | 设备矩阵 | 不同 SoC/Hypervisor profile 有实测证据 |

## 10. 源码与构建目录约定

```text
kernel/
  README.md
  manifest/
    branches.yaml
  host-gki/
    README.md
    configs/
    fragments/
    patches/
    devices/
    scripts/
  guest-kernel/
    README.md
    configs/
    fragments/
    patches/
    dts/
    scripts/
  ack/                 # Actions 工作目录中的完整 repo sync checkout
    common/
    build/kernel/
    common-modules/
    prebuilts/
    .repo/
  references/
    kernel-configs/
    binder-module/
    avf/
  source-lock/
    repo-manifest.xml
    project-revisions.txt
    toolchain.txt
```

仓库提交只保存工程配置、补丁、manifest、脚本和锁文件。完整上游源码通过手动 GitHub Actions 同步并作为 workflow artifact 下载到项目根目录；不把多 GB 上游树写入 Git 普通历史。若后续决定长期托管源码镜像，应单独评估 Git LFS/存储成本、上游许可证和更新策略。


## 关联的免 Root GSI 总体方案

- [双内核引擎与免 Root GSI 虚拟化总体方案](docs/architecture/zero-root-gsi-virtualization-overall-plan.md)
