# ZeroDroid 双内核、Hypervisor 隔离源码与 Kleaf 构建计划

## 1. 目标

建立可复现的完整源码同步与独立构建体系，覆盖：

- Host GKI：物理 Android 设备内核。
- Guest Kernel：虚拟机内运行 Android GSI 的内核。
- Hypervisor：KVM/ARM、Gunyah；设备支持时评估 GenieZone/GZVM。
- Stage-2：Guest Physical Address 到 Host Physical Address 的二阶段地址转换。
- 虚拟中断：GICv3/v4、VGIC、vCPU IRQ 注入和虚拟定时器。
- 受控共享内存：显式共享/借用/捐赠、映射、同步和撤销。
- DMA 隔离：IOMMU/SMMU、设备复位、IRQ remapping 和 DMA buffer 生命周期。

## 2. 源码归属

### ACK/GKI 完整源码

通过 Android 官方 kernel manifest + Repo 下载，完整工作树放在：

```text
kernel/
  upstream/ack/                 # 完整 ACK/GKI Repo checkout
  host-gki/
    kleaf/                      # Host Kleaf 构建契约
    configs/
    patches/
    devices/
  guest-kernel/
    kleaf/                      # Guest Kleaf 构建契约
    configs/
    patches/
    dts/
  source-lock/
```

ACK/GKI 内已经包含 Linux KVM/ARM、Stage-2、VGIC、IOMMU/SMMU、VirtIO、DMA-BUF 等 Linux 内核代码。不要为每个机制再单独 clone 一个互不匹配的 kernel fork。

### 独立 Hypervisor / Android 组件

```text
virtualization/
  upstream/
    gunyah-hypervisor/
    gunyah-resource-manager/
    gunyah-c-runtime/          # Gunyah RM build dependency
    aosp-virtualization/        # AVF、pVM firmware、Microdroid 相关源码
  source-lock/
```

Gunyah hypervisor 与 Resource Manager 是独立仓库。Gunyah Linux Host/Guest 驱动和 UAPI 仍来自 ACK/GKI 内核树。AVF/pVM firmware 源码用于理解 Android 平台集成，不意味着 ZeroDroid 可以在任意设备上替换 Bootloader/EL2 固件。

GenieZone/GZVM 必须按具体 SoC/OEM 的可公开源码、驱动和 UAPI 维护单独适配。当前工作流不会猜测或伪造一个 GZVM 上游仓库；若所选 ACK manifest 不含对应驱动，则记录为缺失并阻止该 backend 进入可用状态。

## 3. 源码同步工作流

`.github/workflows/sync-virtualization-sources.yml` 执行：

1. 校验 ACK manifest branch 和 AOSP branch。
2. 使用 Repo 同步完整 ACK/GKI 工作树。
3. 保存 pinned manifest 和每个 project 的 commit SHA。
4. 完整克隆 Gunyah Hypervisor、Resource Manager 和其构建依赖 C Runtime。
5. 克隆 AOSP Virtualization 模块源码（包含 AVF/pVM firmware 相关源）。
6. 输出 source lock 和同步摘要。
7. 上传包含 `kernel/` 与 `virtualization/` 根目录结构的 Actions artifact。

**注意：GitHub Actions artifact 是下载包，不是将数 GB 上游源码提交到 Git 根目录。** 这样保留完整源码供开发下载，同时避免把上游内核和固件源码复制进项目 Git 历史。artifact 默认保留 30 天；需要长期保存时，应设置归档策略或发布版本化 source bundle。

## 4. Host / Guest Kleaf 分离

Host 和 Guest 即使使用相同 ACK revision，也必须分别维护：

| 项目 | Host GKI | Guest Kernel |
|---|---|---|
| 运行位置 | 物理设备 | VM 内 |
| 目标架构 | ARM64 | ARM64 首期 |
| 构建目录 | `out/host-gki/` | `out/guest-kernel/` |
| 配置目录 | `kernel/host-gki/configs/` | `kernel/guest-kernel/configs/` |
| 设备驱动 | 真实 SoC/vendor | 虚拟平台/VirtIO |
| Hypervisor | Host 驱动/UAPI/EL2 交互 | Guest 侧接口/virtio |
| 交付物 | 设备匹配的 GKI image/modules | Guest kernel image/DTB/modules |

首个可重复构建基线为 `common-android16-6.12`。Host 和 Guest 分别调用 Kleaf AArch64 distribution target，并分别注入独立 `--defconfig_fragment`、执行 config target、验证各自必需符号，归档产物、resolved `.config`、toolchain 与 SHA。当前两个任务是同一 ACK revision 上的两个独立配置构建；不是两个互不相关的内核源码 fork。该基线是编译验证基线，不是任何手机的可刷写镜像。

### Host 构建验收

- Kleaf AArch64 distribution target 构建成功。
- resolved .config、工具链版本、source SHA、artifact SHA-256 可追溯。
- KMI、vendor_dlkm/vendor modules、boot chain 和 DTB/DTBO 单独审计。
- 未通过设备适配验证前，禁止标记为可刷写。

### Guest 构建验收

- 独立 Kleaf 调用和独立产物目录。
- Guest config 与 Host config 分离。
- 虚拟 GIC/timer、PSCI、VirtIO、Binder、文件系统等符号按 backend contract 检查。
- Guest DTB、boot image、ramdisk 和 bootconfig 一致。
- Console boot smoke test 通过后才可进入 Android GSI bring-up。

## 5. 设备配置和 Guest 虚拟硬件 Profile

- Host 设备配置位于 `kernel/host-gki/devices/<device-codename>/`，必须锁定准确 SoC、board、ACK branch、KMI、vendor modules、boot chain、DTB/DTBO。
- Guest 虚拟硬件配置位于 `kernel/guest-kernel/profiles/<backend>/`，按 KVM/ARM、Gunyah、GZVM、AVF ABI 分开维护虚拟 GIC、timer、PSCI、IPA/page-size、共享内存和 VirtIO 拓扑。
- 未提供准确设备型号/SoC 前，只能完成通用 ARM64 Kleaf smoke build，不能生成设备专用 Host GKI 或声称支持该设备。

## 6. 架构适配矩阵

| 目标 | Host GKI | Guest Kernel | 产品定位 |
|---|---|---|---|
| ARM64 / AArch64 | 主目标 | 主目标 | KVM/ARM、Gunyah、GZVM、AVF 设备能力逐项验证 |
| ARMv7 / AArch32 | 不纳入当前 GKI Host 构建 | 仅研究 32-bit Guest/用户态 ABI 的可行性 | 不承诺完整 Android GSI VM；需单独 CPU/Hypervisor/内核支持 |
| ARM 32-bit 旧设备 | 不适用当前 ARM64 EL2 Host 路线 | 不作为首期目标 | ROM 分析、镜像工具和用户态兼容功能 |

ARMv7 的主要限制不是只改一个 Bazel target：当前 GKI/ACK 产品主线、Android 用户空间 ABI、EL2/Hypervisor 平台能力、GIC、设备树和厂商固件均需要独立验证。ARM64 Host 上是否可运行 AArch32 Guest 取决于具体 CPU/Hypervisor 配置和 Guest kernel ABI；不得由 ARM64 构建成功推导。

## 7. 隔离验证矩阵

| 机制 | 最小验证 |
|---|---|
| Hypervisor backend | VM create/destroy、错误码、权限拒绝路径 |
| Stage-2 | GPA 映射/撤销、越界访问 fault、VM 间内存不可见 |
| vCPU | vCPU create/run/stop、异常退出回收 |
| 虚拟中断 | VGIC 配置、IRQ 注入、timer tick、EOI |
| 共享内存 | allowlist、边界、同步、引用计数、撤销后不可访问 |
| IOMMU/SMMU | domain attach/detach、DMA 映射、越界 DMA 阻断 |
| 生命周期 | destroy 后 vCPU、IRQ、FD、内存和 buffer 全部释放 |
| Guest 启动 | early console、initramfs、first-stage init、GSI 启动阶段 |

设备直通默认关闭；只有 IOMMU group、DMA isolation、reset、IRQ remapping 和异常恢复全部通过后才可评估启用。

## 8. ARMv7 与 ARM64 兼容策略

- 所有 VM Hypervisor 首期主线以 ARM64 为准。
- ARMv7 用户态工具可以独立交叉编译，但不能称为 ARMv7 VM。
- 32-bit Guest 只能在实际 Hypervisor/CPU 支持 AArch32 EL1、对应 GIC 和内核镜像时单独启用。
- 旧 ARM 设备默认进入 ROM 分析/兼容工具等级，不显示“完整 GSI 虚拟机可用”。

## 9. 禁止的错误实现

- 不将 QEMU/AEmulator 引入 ZeroDroid 生产运行时。
- 不把 KVM、Gunyah、GZVM 的 ioctl/UAPI 互相伪装。
- 不通过 Hook、ptrace、伪造 ioctl 返回值或 SELinux 绕过创建虚假的 VM 状态。
- 不把普通共享内存等同于隔离；不在未验证 IOMMU/SMMU 时开放 DMA 直通。
- 不把 GKI 构建成功等同于目标设备可启动。

## 10. 当前交付状态

本次变更新增源码同步工作流、Host/Guest 构建配置契约和源码归属文档。工作流必须在 GitHub Actions 手动运行后才会实际下载上游源码并生成 artifact。未运行前不声称源码已下载；未有 CI 运行记录前不声称 Kleaf 构建成功；未在具体设备完成 VM 测试前不声称隔离功能已验证。


设备级验收细则见 [device-isolation-qualification.md](../validation/device-isolation-qualification.md)。Host GKI profile 和 Guest 虚拟硬件 profile 规范分别见 `kernel/host-gki/devices/README.md` 与 `kernel/guest-kernel/profiles/README.md`。
