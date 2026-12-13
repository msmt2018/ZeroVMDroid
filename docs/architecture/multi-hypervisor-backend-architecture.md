# 多 Hypervisor 后端架构与 ARM64 设备能力模型

> 状态：架构设计与源码研究基线。此文档不表示 Gunyah、GenieZone 或 KVM 已在 ZeroDroid 中完成适配或已在任何手机上通过启动验证。

## 1. 目标与范围

ZeroDroid 的 Host Runtime 需要面向 Root ARM64 Android 设备提供可扩展的虚拟化后端选择。设备可能暴露 Linux KVM、Qualcomm Gunyah 或 MediaTek GenieZone（GZVM）接口；也可能完全没有可用的硬件虚拟化接口。

后端模型必须遵循三个原则：

1. **原生 ABI 独立适配**：KVM、Gunyah 和 GZVM 各自具有不同的内核 UAPI、设备模型和生命周期语义，不允许把 `/dev/gunyah` 或 `/dev/gzvm` 伪装成 `/dev/kvm`。
2. **能力探测而非节点猜测**：设备节点存在只是探测起点。必须验证权限、ioctl ABI、内核功能、VM/vCPU 创建、Guest 内存映射、IRQ/定时器与设备模型能力。
3. **诚实降级**：无硬件后端时可进入 ROM 分析、容器兼容或自研软件执行模式；不得宣称 Root 或用户态 Hook 可以凭空创建 EL2/KVM。

## 2. 后端分层

```text
Android App (Compose Material 3)
        |
VM Orchestrator / Capability Policy
        |
GuestHypervisorBackend SPI
        |
        +-- KvmBackend       -> /dev/kvm + KVM ioctls
        +-- GunyahBackend    -> Gunyah Linux driver UAPI / hypercalls
        +-- GzvmBackend      -> GenieZone gzvm driver UAPI
        +-- AvfBackend       -> supported Android AVF public APIs
        +-- SoftwareBackend  -> ZeroDroid-owned CPU execution + SoftMMU
        +-- ContainerBackend -> shared host kernel; explicitly not a VM
```

每个 Backend 应实现独立 Adapter，并返回统一的能力模型，而不是暴露原始 ioctl 给 Kotlin/UI：

- `probe()`：设备、驱动、权限、内核 ABI、EL2/固件状态探测；
- `getCapabilities()`：vCPU、内存、IRQ、定时器、设备直通、快照等能力；
- `createVm(profile)`：创建带类型化句柄的 VM Session；
- `mapGuestMemory(region)`：校验页对齐、溢出、重叠和访问权限；
- `createVcpu(config)` / `runVcpu()`：vCPU 生命周期；
- `configureInterruptController()` / `configureTimers()`；
- `attachDevice(deviceSpec)`：VirtIO/块设备/控制台/网络/显示；
- `boot(artifacts)`、`stop()`、`destroy()`；
- 结构化错误：NotPresent、PermissionDenied、AbiMismatch、UnsupportedFeature、El2Unavailable、ResourceExhausted、FirmwareMismatch、DeviceBusy。

## 3. 各后端边界

### 3.1 KVM

- 主要接口：`/dev/kvm`，`KVM_GET_API_VERSION`、VM/vCPU/内存/IRQ ioctl。
- 必须检查 KVM API version、目标架构能力、内核配置、设备节点权限、SELinux、EL2 状态及实际 VM 创建结果。
- Root 只能改变应用可访问的权限边界，不能给不具备 EL2/内核 KVM 支持的设备创造硬件虚拟化能力。
- 如果设备内核包含 KVM 但节点未暴露，先调查驱动是否加载、内核配置、SELinux 与设备策略；不得假设创建一个字符设备节点就能补出内核驱动。
- 若 EL2 已由厂商 Hypervisor 固定占用，不能假定 KVM 可以并行取得 EL2。

### 3.2 Qualcomm Gunyah

- 上游 Hypervisor：`https://github.com/quic/gunyah-hypervisor`。
- Root VM / Resource Manager：`https://github.com/quic/gunyah-resource-manager`。
- C Runtime：`https://github.com/quic/gunyah-c-runtime`。
- Setup/build scripts：`https://github.com/quic/gunyah-support-scripts`。
- Linux Host driver 与 UAPI 资料位于 Android Common Kernel / Linux 的 Gunyah virtualization driver 源码中。
- Gunyah 是独立 Type-1 Hypervisor；Host Linux 驱动负责向 VMM 提供 VM/vCPU 管理接口。Gunyah hypercall 与 Linux driver UAPI 不等于 KVM ioctl。
- Android 设备上的 Gunyah 可用性依赖 SoC、Bootloader/固件、厂商分区/启动链、Host kernel driver 和设备策略。仅发现设备节点或某个 Gunyah 二进制不足以证明可创建 Guest。

### 3.3 MediaTek GenieZone (GZVM)

- GenieZone 是 MediaTek ARM64 平台的 Type-1 Hypervisor。
- Linux Host driver 位于 Android Common Kernel 的 `drivers/virt/geniezone/`，相关说明位于 `Documentation/virt/geniezone/`；UAPI 头文件与 ioctl 定义以所选内核 revision 为准。
- 当前源码清单中的 `android-common-kernel` 已覆盖该驱动源码，不再另行克隆同一内核仓库以制造重复副本。
- GZVM 使用自身的 VM/vCPU/memory/interrupt ABI，必须由 `GzvmBackend` 独立适配。不能把 GZVM 的 ioctl 编号、结构体或 FD 语义映射成 KVM ABI。
- 驱动源码存在不代表某台 MTK 设备启用了 GenieZone；还需确认 Hypervisor 固件、内核配置、设备节点、权限、厂商策略与实际 VM 创建。

### 3.4 AVF

- AVF 是 Android 系统侧虚拟化框架，提供公开的 API/服务和受支持的 VM 管理路径。
- `com.android.virt` APEX、VirtualizationService、pVM firmware、内核 pKVM 与启动链是不同层次。
- 应用只通过设备实际支持且允许调用的 AVF 接口工作；不能将 AVF 用户空间组件存在误判为当前 APK 获得 Hypervisor 管理权限。
- AVF/pKVM 的受保护 VM 能力不能等同于通用任意 GSI VM 能力。

### 3.5 Software / Container

- SoftwareBackend 必须由 ZeroDroid 自己提供 CPU execution/DBT、Guest RAM、SoftMMU、异常/中断、定时器和设备模型，不能只是 Hook 系统调用。
- ContainerBackend 共享 Host Kernel，只能运行兼容的用户态组件；UI 和诊断必须明确标注“共享内核容器”，不能显示为独立 Android VM。

## 4. 设备探测状态机

```text
DISCOVER
  -> NODE_PRESENT
  -> OPEN_ALLOWED
  -> ABI_QUERY_OK
  -> DRIVER_FEATURES_QUERY_OK
  -> VM_CREATE_OK
  -> GUEST_MEMORY_MAP_OK
  -> VCPU_CREATE_OK
  -> IRQ_TIMER_READY
  -> DEVICE_MODEL_READY
  -> BOOT_TEST_PASSED
```

任一阶段失败都要保存 errno、ioctl/feature 结果、内核版本、设备 ABI、权限/SELinux 诊断和阶段状态。节点缺失、打开失败、ABI 不匹配、EL2 不可用、VM 创建失败和 Guest 启动失败必须是不同错误。

不得只用 `test -e /dev/kvm` 或 Root 检测结果作为后端可用判断。

## 5. Root 与“自行提供 KVM”的边界

Root 权限不是 Hypervisor，也不是内核驱动。没有可用 KVM 时，可能的工程路径只有：

1. 设备本身已有 KVM 驱动和硬件虚拟化支持，但接口因模块/权限/策略未暴露：经设备所有者授权后诊断并修复可访问性。
2. 设备内核支持该 SoC/EL2，但未启用 KVM：为该设备构建/移植匹配的内核与启动配置，并处理 Bootloader、固件、签名和启动链约束。
3. EL2 已被厂商 Hypervisor 占用：研究厂商公开的 VM 服务接口（例如 Gunyah/GZVM），或接受该设备无法使用 KVM 的结论。
4. SoC/固件没有可供 Host 使用的硬件虚拟化能力：使用自研软件执行后端，性能与兼容性另行评估。

在 Android userspace 内编译一个名为 KVM 的 .so、创建 `/dev/kvm` 节点、拦截 ioctl 或包装另一种 Hypervisor ABI，都不能生成真正的 KVM 内核能力。

## 6. 源码与许可证策略

- Gunyah Hypervisor、Resource Manager、C Runtime、Support Scripts 分别保存为独立上游快照，保留各自 LICENSE、NOTICE、commit 和导入元数据。
- Gunyah 官方项目采用 BSD-3-Clause（以每个仓库当前 LICENSE 文件为准）。
- GZVM driver 作为 Android Common Kernel 的一部分导入；保留内核 GPL-2.0/SPDX 与对应上游版权声明。
- 不能把 Gunyah Hypervisor 的 BSD 许可套用到 Linux driver，也不能把 Android Common Kernel 的 GPL 许可套用到所有厂商固件。
- 上游源码快照只用于研究/适配。任何生产链接、复制或派生必须逐项做许可证与依赖审计。

## 7. 当前实现阶段与验收

### P0 — 源码和设备能力盘点
- [x] Gunyah 官方 Hypervisor / Resource Manager / C Runtime / Support Scripts 进入克隆清单（待工作流成功后标记已导入）。
- [x] GZVM 源码定位到既有 Android Common Kernel 上游，不重复克隆。
- [ ] 读取每个设备的真实节点、驱动 ABI、权限和内核配置。
- [ ] 建立后端探测报告 schema 和单元测试。

### P1 — Backend SPI 与探测
- [ ] 定义 Kotlin/Native 稳定 Backend SPI 和 C ABI。
- [ ] KVM/Gunyah/GZVM/AVF 分离 Adapter。
- [ ] 设备探测只返回能力，不在未授权状态下自动修改系统。
- [ ] 对每种 ABI 建立独立的 ioctl/结构体版本测试。

### P2 — Guest 启动与设备模型
- [ ] Guest RAM、vCPU、IRQ、timer、VirtIO block/console/net。
- [ ] GSI + Guest Kernel + DTB/ramdisk + vendor compatibility profile。
- [ ] 端到端串口启动、Guest readiness、停止和清理测试。

### P3 — 图形与多设备验证
- [ ] GLES/Vulkan host backend 与 Guest virtual GPU transport 分层。
- [ ] 多 SoC 真机矩阵，区分 KVM/Gunyah/GZVM/Software/Container 能力等级。
- [ ] 记录性能、稳定性、温控和内存峰值。

## 8. 官方参考

- [Gunyah Hypervisor](https://github.com/quic/gunyah-hypervisor)
- [Gunyah Resource Manager](https://github.com/quic/gunyah-resource-manager)
- [Gunyah C Runtime](https://github.com/quic/gunyah-c-runtime)
- [Gunyah support scripts](https://github.com/quic/gunyah-support-scripts)
- [Linux Gunyah documentation](https://docs.kernel.org/virt/gunyah/index.html)
- [Android Common Kernel](https://android.googlesource.com/kernel/common/)
- [GenieZone documentation in Android Common Kernel](https://android.googlesource.com/kernel/common/+/HEAD/Documentation/virt/geniezone/introduction.rst)
- [AVF source](https://android.googlesource.com/platform/packages/modules/Virtualization/)
