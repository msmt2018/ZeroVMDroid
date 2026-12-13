# DroidVM 上游源码研究记录

> 类型：外部项目源码研究快照  
> 上游：Droid-VM/DroidVM  
> 固定 revision：5412389651e3077bbac2614c1f8ab269d2d97c4a（2026-12-13 查询到的 master HEAD）  
> 目标目录：third_party/upstream/DroidVM-master/  
> 导入方式：GitHub Actions 完整克隆，递归初始化 Git submodules，拉取 Git LFS，再将真实文件快照写入 ZeroDroid 仓库。  
> 当前状态：本文件和导入工作流属于导入机制；只有工作流成功且目标目录提交后，才能标记源码已下载。

## 1. 项目定位

DroidVM 是 Android Root 环境下的硬件虚拟机管理器，面向 Android 13/API 33+、ARM64 设备和设备实际开放的 Hypervisor 接口。其 README 声明支持：

- Qualcomm Gunyah：/dev/gunyah
- MediaTek GenieZone：/dev/gzvm
- Linux KVM：/dev/kvm

其应用层负责 VM 管理，配合原生 droidvmd daemon、WebUI、VMM、固件和虚拟设备组件。上游项目描述的 VMM 包含 crosvm 与 QEMU 两条实现路线。

## 2. 上游仓库组成与子模块

主仓库的 .gitmodules 声明以下依赖：

| 路径 | 上游 | 研究内容 |
|---|---|---|
| app/src/main/cpp/jsoncpp | open-source-parsers/jsoncpp | JSON C++ 库依赖 |
| app/src/main/cpp/udisasm | bztsrc/udisasm（GitLab） | 指令反汇编辅助组件 |
| app/src/main/cpp/libvncserver | Droid-VM/libvncserver | VNC 服务端实现 |
| app/src/main/assets/prebuilts | Droid-VM/DroidVM-Prebuilts | 上游预编译运行时工件；仅作审计参考 |
| daemon | Droid-VM/DroidVM-Daemon | C++ daemon、VM runtime、存储、网络和服务 API |
| webui | Droid-VM/DroidVM-WebUI | Vue 3 Web 控制台 |

导入流程必须递归初始化这些 submodule，并记录每个 submodule 的实际 commit。预编译文件与源代码分开审计，不将二进制预制件视为 ZeroDroid 的可复现构建产物。

## 3. ZeroDroid 应重点研究的模块

| 研究方向 | DroidVM 参考点 | ZeroDroid 的研究/实现目标 |
|---|---|---|
| Hypervisor backend | Gunyah、GenieZone、KVM 的设备发现和适配 | 定义能力探测与 Backend Adapter；分别验证 VM/VMID、内存共享、IRQ、vCPU 和退出原因语义 |
| Privileged daemon | droidvmd | 研究 App↔Daemon IPC、权限边界、生命周期管理、崩溃恢复；ZeroDroid 自行定义受限 RPC，不暴露任意 Shell |
| VMM | crosvm 集成 | 研究 Rust VMM 的设备模型、VirtIO、内存管理和生命周期设计；ZeroDroid 生产核心按项目约束独立实现/适配 |
| Storage | raw/qcow2 等磁盘操作 | 研究镜像后端、只读 Base + COW、快照、克隆和一致性策略 |
| Graphics | VirGL、gfxstream、2D 软件渲染、VNC | 对比 Guest Scanout、Host Renderer、帧传输、Fence、远程显示；结合 ZeroDroid ANGLE 计划 |
| Network | bridge、NAT、DHCP、IPv4/IPv6 | 研究网络隔离、虚拟交换、DHCP、路由与宿主权限要求 |
| Shared folders | VirtFS/9p | 研究 Guest-host 文件共享协议、路径授权、UID/GID 映射和目录穿越防护 |
| Firmware / boot | UEFI、直接 Kernel Boot | 对比 EDK2 启动与 direct boot；Android GSI 仍需专门 Guest Kernel、DTB、ramdisk、VINTF/HAL 和 AVB 适配 |
| Display UX | VNC、外接屏幕投射、触控板 | 仅借鉴会话/输入交互，不直接复制上游 UI；ZeroDroid UI 仍按 Compose Material 3 实现 |

## 4. 不能直接照搬的部分

1. QEMU 不进入 ZeroDroid 生产执行核心。上游同时支持 QEMU 与 crosvm；本项目只把其 QEMU 集成作为架构/测试对照，不复制其执行引擎，不将 QEMU 二进制或运行时作为 ZeroDroid 依赖。
2. crosvm 也不是自动成为 ZeroDroid 的自研核心。可研究其 Rust VMM、VirtIO、内存和设备模型设计；是否复用任何代码必须单独评估许可证、依赖闭包、架构兼容和项目目标。
3. Linux/Windows VM 能启动，不代表 Android GSI 可以直接启动。Android Guest 额外要求 Android 启动链、Guest Kernel/GKI、Binder、SELinux、VINTF、HAL、动态分区、AVB/verity 和 Android 图形栈适配。
4. Root 不是 Hypervisor。必须分别验证设备节点、权限、API 初始化、VM 创建、vCPU 执行和 Guest 启动；不能只根据 SoC 型号或 Root 状态宣称兼容。
5. 硬件后端不是同构 API。Gunyah、GenieZone、KVM、AVF 的 VM 生命周期、内存共享/保护、IRQ、设备模型和平台授权都不同，不能仅以设备节点存在就认为后端已实现。
6. 上游预编译工件不作为可复现构建证明。需要单独记录来源、哈希、ABI、构建脚本和许可证；正式构建应从锁定源码和工具链生成。

## 5. 许可证与再分发

上游 DroidVM 主仓库声明 GPL-3.0。导入时保留原始 LICENSE.txt、版权声明、NOTICE 和每个 submodule 自身的许可证。不能把主仓库 GPL-3.0 推断为所有子模块统一许可证；也不能把所有预编译文件视为自动获得再分发许可。任何代码复制、链接或二进制分发前，必须生成逐组件 SBOM 与许可证审查记录。

## 6. 研究产出与验收

- [ ] 主仓库源码完整存在于 third_party/upstream/DroidVM-master/。
- [ ] UPSTREAM.md 记录主仓库 revision、导入时间、克隆 URL 和导入方式。
- [ ] UPSTREAM_SUBMODULES.txt 记录全部递归 submodule commit。
- [ ] 子模块源文件完整；Git LFS 文件已物化，不残留 pointer。
- [ ] 原始许可证、NOTICE、版权声明完整保留。
- [ ] 形成 Gunyah / GenieZone / KVM 能力矩阵与调用链分析。
- [ ] 将可借鉴的设计转化为 ZeroDroid 自有接口和测试，不直接将上游功能状态映射为 ZeroDroid 已实现状态。
- [ ] 不引入 QEMU 生产运行依赖。

## 7. 参考链接

- [DroidVM 主仓库](https://github.com/Droid-VM/DroidVM)
- [上游 README](https://github.com/Droid-VM/DroidVM/blob/master/README.md)
- [上游 .gitmodules](https://github.com/Droid-VM/DroidVM/blob/master/.gitmodules)
- [DroidVM 官方文档](https://droid-vm.github.io/)
